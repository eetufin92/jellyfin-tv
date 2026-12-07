#include "MpvPlayerItem.hpp"

#include <MpvController>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPointer>
#include <QQuickWindow>
#include <QScreen>
#include <QStandardPaths>
#include <QTimer>
#include <QVariantMap>

#ifdef Q_OS_ANDROID
#include "AndroidFrameGenRenderer.hpp"
#include <QJniEnvironment>
#include <QJniObject>
#elif defined(JELLYFIN_TV_HAS_ONNXRUNTIME)
#include "WinAiRenderer.hpp"
#include <MpvController>
#endif

#ifndef JELLYFIN_TV_SHADER_DIR
#define JELLYFIN_TV_SHADER_DIR "/usr/local/share/jellyfin-tv/shaders"
#endif

MpvPlayerItem::MpvPlayerItem(QQuickItem *parent)
    : MpvAbstractItem(parent)
{
    connect(this, &MpvAbstractItem::ready, this, &MpvPlayerItem::onMpvReady);
    connect(mpvController(), &MpvController::propertyChanged, this, &MpvPlayerItem::onPropertyChanged);
    connect(mpvController(), &MpvController::fileLoaded, this, &MpvPlayerItem::onFileLoaded);
    connect(mpvController(), &MpvController::endFile, this, &MpvPlayerItem::onEndFile);
}

void MpvPlayerItem::onMpvReady()
{
    m_ready = true;
#ifdef Q_OS_ANDROID
    setProperty(QStringLiteral("hwdec"), QStringLiteral("mediacodec-copy"));
    setProperty(QStringLiteral("ao"), QStringLiteral("audiotrack,opensles"));
#elif defined(Q_OS_WIN)
    setProperty(QStringLiteral("hwdec"), QStringLiteral("auto-safe"));
    setProperty(QStringLiteral("ao"), QStringLiteral("wasapi"));
#elif defined(Q_OS_LINUX)
    setProperty(QStringLiteral("hwdec"), QStringLiteral("auto-safe"));
    setProperty(QStringLiteral("ao"), QStringLiteral("pipewire,pulse"));
#else
    setProperty(QStringLiteral("hwdec"), QStringLiteral("auto-safe"));
#endif
    setProperty(QStringLiteral("client-name"), QStringLiteral("jellyfin-tv"));
    setProperty(QStringLiteral("keep-open"), QStringLiteral("yes"));
    setProperty(QStringLiteral("sub-auto"), QStringLiteral("no"));
    setProperty(QStringLiteral("ytdl"), QStringLiteral("no"));
    setProperty(QStringLiteral("cache"), QStringLiteral("yes"));
    setProperty(QStringLiteral("demuxer-max-bytes"), QStringLiteral("150MiB"));
    setProperty(QStringLiteral("demuxer-readahead-secs"), 30);
    setProperty(QStringLiteral("sub-font-size"), 46);
    setProperty(QStringLiteral("sub-border-size"), 2.5);
    setProperty(QStringLiteral("osd-level"), 0);
    setPreferredHighRefreshRate(m_frameGenMode != QStringLiteral("off"));
    ensureFrameSwappedConnection(window());
    refreshDisplayHz();
    applyInterpolationSettings();
    setHdrToneMapping(m_hdrToneMapping);
    setProperty(QStringLiteral("speed"), m_playbackSpeed);
    setProperty(QStringLiteral("panscan"), m_panscan);
    applyShaders();

    observeProperty(QStringLiteral("time-pos"), MPV_FORMAT_DOUBLE);
    observeProperty(QStringLiteral("duration"), MPV_FORMAT_DOUBLE);
    observeProperty(QStringLiteral("pause"), MPV_FORMAT_FLAG);
    observeProperty(QStringLiteral("eof-reached"), MPV_FORMAT_FLAG);
    observeProperty(QStringLiteral("aid"), MPV_FORMAT_INT64);
    observeProperty(QStringLiteral("sid"), MPV_FORMAT_INT64);
    observeProperty(QStringLiteral("video-params/w"), MPV_FORMAT_INT64);
    observeProperty(QStringLiteral("video-params/h"), MPV_FORMAT_INT64);
    observeProperty(QStringLiteral("container-fps"), MPV_FORMAT_DOUBLE);
    observeProperty(QStringLiteral("track-list"), MPV_FORMAT_NODE);

    if (!m_pendingUrl.isEmpty()) {
        const QString url = m_pendingUrl;
        m_pendingUrl.clear();
        loadMedia(url, m_pendingStart, m_pendingAid, m_pendingSid,
                  m_pendingExtSubPath, m_pendingExtSubTitle, m_pendingExtSubLang,
                  m_shaderProfile, m_pendingStartPaused);
    }
}

void MpvPlayerItem::loadMedia(const QString &url,
                              double startSeconds,
                              int aid,
                              int sid,
                              const QString &pendingExternalSubPath,
                              const QString &pendingExternalSubTitle,
                              const QString &pendingExternalSubLang,
                              const QString &shaderProfile,
                              bool startPaused)
{
    m_pendingExtSubPath = pendingExternalSubPath;
    m_pendingExtSubTitle = pendingExternalSubTitle;
    m_pendingExtSubLang = pendingExternalSubLang;
    setShaderProfile(shaderProfile);

    if (!m_ready) {
        m_pendingUrl = url;
        m_pendingStart = startSeconds;
        m_pendingAid = aid;
        m_pendingSid = sid;
        m_pendingStartPaused = startPaused;
        return;
    }

    m_eofSignaled = false;
    m_mediaLoaded = false;
    m_resumeSeekTarget = (startSeconds > 0.5) ? startSeconds : 0.0;
    m_resumeSeekPending = (m_resumeSeekTarget > 0.5);
    m_resumeSeekReissued = false;
    m_mpvReportedPos = 0.0;
    if (m_resumeSeekPending) {
        m_resumeGuardTimer.start();
    } else {
        m_resumeGuardTimer.invalidate();
    }
    m_position = m_resumeSeekTarget;
    m_duration = 0.0;
    m_videoWidth = 0;
    m_videoHeight = 0;
    m_containerFps = 0.0;
    Q_EMIT mediaLoadedChanged();
    Q_EMIT positionChanged();
    Q_EMIT durationChanged();

    setProperty(QStringLiteral("start"), m_resumeSeekTarget > 0.5
                                            ? QVariant(QString::number(m_resumeSeekTarget, 'f', 1))
                                            : QVariant(QStringLiteral("none")));
    setProperty(QStringLiteral("aid"), aid > 0 ? QVariant(aid) : QVariant(QStringLiteral("auto")));
    setProperty(QStringLiteral("sid"), sid > 0 ? QVariant(sid) : QVariant(QStringLiteral("no")));
    setSubDelay(0.0);
    setPlaybackSpeed(1.0);
    setProperty(QStringLiteral("pause"), startPaused);

    command(QStringList{QStringLiteral("loadfile"), url, QStringLiteral("replace")});
}

void MpvPlayerItem::stopMedia()
{
    m_pendingUrl.clear();
    m_pendingExtSubPath.clear();
    m_resumeSeekPending = false;
    m_resumeSeekTarget = 0.0;
    m_resumeSeekReissued = false;
    m_mediaLoaded = false;
    m_videoWidth = 0;
    m_videoHeight = 0;
    m_containerFps = 0.0;
    Q_EMIT mediaLoadedChanged();
    Q_EMIT videoParamsChanged();
    setPlaybackSpeed(1.0);
    setPanscan(0.0);
    if (m_ready) {
        command(QStringList{QStringLiteral("stop")});
    }
}

void MpvPlayerItem::togglePause()
{
    setPaused(!m_paused);
}

void MpvPlayerItem::setPaused(bool pause)
{
    if (!m_ready) return;
    setProperty(QStringLiteral("pause"), pause);
}

void MpvPlayerItem::seekAbsolute(double seconds)
{
    if (!m_ready) return;
    m_resumeSeekPending = false;
    m_eofSignaled = false;
    command(QStringList{QStringLiteral("seek"), QString::number(qMax(0.0, seconds), 'f', 3), QStringLiteral("absolute")});
}

void MpvPlayerItem::seekRelative(double deltaSeconds)
{
    if (!m_ready) return;
    m_resumeSeekPending = false;
    m_eofSignaled = false;
    command(QStringList{QStringLiteral("seek"), QString::number(deltaSeconds, 'f', 3), QStringLiteral("relative")});
}

void MpvPlayerItem::selectAudioTrack(int aid)
{
    if (!m_ready) return;
    setProperty(QStringLiteral("aid"), aid > 0 ? QVariant(aid) : QVariant(QStringLiteral("auto")));
}

void MpvPlayerItem::selectSubtitleTrack(int sid)
{
    if (!m_ready) return;
    setProperty(QStringLiteral("sid"), sid > 0 ? QVariant(sid) : QVariant(QStringLiteral("no")));
}

void MpvPlayerItem::addExternalSubtitle(const QString &localPath, const QString &title, const QString &lang, bool select)
{
    if (!m_ready || localPath.isEmpty()) return;
    QStringList args{
        QStringLiteral("sub-add"),
        localPath,
        select ? QStringLiteral("select") : QStringLiteral("cached"),
    };
    if (!title.isEmpty() || !lang.isEmpty()) {
        args.append(title.isEmpty() ? lang : title);
        if (!lang.isEmpty()) {
            args.append(lang);
        }
    }
    command(args);
}

void MpvPlayerItem::setSubDelay(double seconds)
{
    if (qFuzzyCompare(m_subDelay + 100.0, seconds + 100.0)) return;
    m_subDelay = seconds;
    if (m_ready) {
        setProperty(QStringLiteral("sub-delay"), m_subDelay);
    }
    Q_EMIT subDelayChanged();
}

void MpvPlayerItem::setShaderProfile(const QString &profile)
{
    const QString norm = (profile == QStringLiteral("anime4k-fast") || profile == QStringLiteral("anime4k-hq"))
                             ? profile
                             : QStringLiteral("off");
    if (m_shaderProfile == norm && m_ready) return;
    m_shaderProfile = norm;
    applyShaders();
    Q_EMIT shaderProfileChanged();
}

void MpvPlayerItem::setDisplayResample(bool enabled)
{
    m_displayResample = enabled;
    applyInterpolationSettings();
}

void MpvPlayerItem::setFrameGenMode(const QString &mode)
{
    static const QStringList kValidModes = {
        QStringLiteral("off"),
        QStringLiteral("tscale-oversample"),
        QStringLiteral("tscale-linear"),
        QStringLiteral("tscale-catmull"),
    };
    const QString norm = kValidModes.contains(mode) ? mode : QStringLiteral("off");
    if (m_frameGenMode == norm && m_ready) return;
    m_frameGenMode = norm;
    const bool active = (norm != QStringLiteral("off"));
    setPreferredHighRefreshRate(active);
    ensureFrameSwappedConnection(window());
    refreshDisplayHz();
    applyInterpolationSettings();
    if (!active) {
        m_frameGenLoopActive.store(false, std::memory_order_release);
        setFrameGenStats(QString());
    }
    update();
    Q_EMIT frameGenModeChanged();
}

void MpvPlayerItem::tickFrameGen()
{
    m_tickCounter.fetch_add(1, std::memory_order_relaxed);
    if (!m_mediaLoaded || m_paused) return;
    if (m_frameGenMode != QStringLiteral("off") || winAiActive()) {
        update();
    }
}

void MpvPlayerItem::setAiFrameGenModel(const QString &model)
{
    const QString clean = model.trimmed();
    if (m_aiFrameGenModel == clean) return;
    m_aiFrameGenModel = clean;
    if (!winAiActive()) {
        setWinAiStats(QString());
        setFrameGenLoopActive(false);
    } else {
        ensureFrameSwappedConnection(window());
    }
    applyInterpolationSettings();
    update();
    Q_EMIT aiConfigChanged();
}

void MpvPlayerItem::setAiFrameGenMultiplier(int multiplier)
{
    const int clamped = qBound(2, multiplier, 4);
    if (m_aiFrameGenMultiplier == clamped) return;
    m_aiFrameGenMultiplier = clamped;
    update();
    Q_EMIT aiConfigChanged();
}

void MpvPlayerItem::setAiUpscaleModel(const QString &model)
{
    const QString clean = model.trimmed();
    if (m_aiUpscaleModel == clean) return;
    m_aiUpscaleModel = clean;
    if (!winAiActive()) {
        setWinAiStats(QString());
        setFrameGenLoopActive(false);
    } else {
        ensureFrameSwappedConnection(window());
    }
    applyInterpolationSettings();
    update();
    Q_EMIT aiConfigChanged();
}

void MpvPlayerItem::setWinAiStats(const QString &stats)
{
    if (m_winAiStats == stats) return;
    m_winAiStats = stats;
    Q_EMIT winAiStatsChanged();
}

void MpvPlayerItem::setPreferredHighRefreshRate(bool enable)
{
#ifdef Q_OS_ANDROID
    QPointer<MpvPlayerItem> safeThis(this);
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([enable, safeThis]() {
        QJniObject activity = QNativeInterface::QAndroidApplication::context();
        if (!activity.isValid()) return;
        QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
        if (!window.isValid()) return;
        QJniObject lp = window.callObjectMethod("getAttributes", "()Landroid/view/WindowManager$LayoutParams;");
        if (!lp.isValid()) return;

        if (!enable) {
            lp.setField<jint>("preferredDisplayModeId", 0);
            lp.setField<jfloat>("preferredRefreshRate", 0.0f);
            window.callMethod<void>("setAttributes", "(Landroid/view/WindowManager$LayoutParams;)V", lp.object());
        } else {
            QJniObject display;
            if (QNativeInterface::QAndroidApplication::sdkVersion() >= 30) {
                display = activity.callObjectMethod("getDisplay", "()Landroid/view/Display;");
            }
            if (!display.isValid()) {
                QJniObject wm = activity.callObjectMethod("getSystemService",
                                                          "(Ljava/lang/String;)Ljava/lang/Object;",
                                                          QJniObject::fromString(QStringLiteral("window")).object<jstring>());
                if (wm.isValid()) {
                    display = wm.callObjectMethod("getDefaultDisplay", "()Landroid/view/Display;");
                }
            }
            if (display.isValid()) {
                QJniObject curMode = display.callObjectMethod("getMode", "()Landroid/view/Display$Mode;");
                QJniObject modesObj = display.callObjectMethod("getSupportedModes", "()[Landroid/view/Display$Mode;");
                if (curMode.isValid() && modesObj.isValid()) {
                    const jint curW = curMode.callMethod<jint>("getPhysicalWidth", "()I");
                    const jint curH = curMode.callMethod<jint>("getPhysicalHeight", "()I");
                    jint bestModeId = curMode.callMethod<jint>("getModeId", "()I");
                    jfloat bestHz = curMode.callMethod<jfloat>("getRefreshRate", "()F");

                    QJniEnvironment env;
                    auto modesArr = modesObj.object<jobjectArray>();
                    const jsize count = env->GetArrayLength(modesArr);
                    for (jsize i = 0; i < count; ++i) {
                        QJniObject m = QJniObject::fromLocalRef(env->GetObjectArrayElement(modesArr, i));
                        if (!m.isValid()) continue;
                        const jint w = m.callMethod<jint>("getPhysicalWidth", "()I");
                        const jint h = m.callMethod<jint>("getPhysicalHeight", "()I");
                        const jfloat hz = m.callMethod<jfloat>("getRefreshRate", "()F");
                        if (w == curW && h == curH && hz > bestHz + 0.1f) {
                            bestHz = hz;
                            bestModeId = m.callMethod<jint>("getModeId", "()I");
                        }
                    }
                    lp.setField<jint>("preferredDisplayModeId", bestModeId);
                    lp.setField<jfloat>("preferredRefreshRate", bestHz);
                    window.callMethod<void>("setAttributes", "(Landroid/view/WindowManager$LayoutParams;)V", lp.object());
                }
            }
        }

        QJniEnvironment env;
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
        }
        if (safeThis) {
            QMetaObject::invokeMethod(safeThis, [safeThis]() {
                if (safeThis) {
                    QTimer::singleShot(150, safeThis, [safeThis]() {
                        if (safeThis) safeThis->refreshDisplayHz();
                    });
                }
            }, Qt::QueuedConnection);
        }
    });
#else
    Q_UNUSED(enable)
#endif
}

void MpvPlayerItem::ensureFrameSwappedConnection(QQuickWindow *win)
{
    if (!win) {
        if (m_frameSwappedConn) {
            disconnect(m_frameSwappedConn);
            m_frameSwappedConn = {};
        }
        return;
    }
#if defined(Q_OS_ANDROID) || defined(JELLYFIN_TV_HAS_ONNXRUNTIME)
    if (!m_frameSwappedConn) {
        m_frameSwappedConn = connect(win, &QQuickWindow::frameSwapped,
                                     this, &MpvPlayerItem::onWindowFrameSwapped,
                                     Qt::QueuedConnection);
    }
#endif
}

void MpvPlayerItem::setFrameGenStats(const QString &stats)
{
    if (m_frameGenStats == stats) return;
    m_frameGenStats = stats;
    Q_EMIT frameGenStatsChanged();
}

void MpvPlayerItem::refreshDisplayHz()
{
    double hz = 0.0;

#ifdef Q_OS_ANDROID
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (context.isValid()) {
        QJniObject display;
        if (QNativeInterface::QAndroidApplication::sdkVersion() >= 30) {
            display = context.callObjectMethod("getDisplay", "()Landroid/view/Display;");
        }
        if (!display.isValid()) {
            QJniObject wm = context.callObjectMethod("getSystemService",
                                                     "(Ljava/lang/String;)Ljava/lang/Object;",
                                                     QJniObject::fromString(QStringLiteral("window")).object<jstring>());
            if (wm.isValid()) {
                display = wm.callObjectMethod("getDefaultDisplay", "()Landroid/view/Display;");
            }
        }
        if (display.isValid()) {
            hz = static_cast<double>(display.callMethod<jfloat>("getRefreshRate", "()F"));
        }
        QJniEnvironment env;
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
        }
    }
#endif

    if (hz <= 1.0 && window() && window()->screen()) {
        hz = window()->screen()->refreshRate();
    }
    if (hz <= 1.0 && QGuiApplication::primaryScreen()) {
        hz = QGuiApplication::primaryScreen()->refreshRate();
    }

    if (hz > 1.0 && !qFuzzyCompare(hz, m_displayRefreshHz)) {
        m_displayRefreshHz = hz;
        Q_EMIT displayRefreshHzChanged();
    }
}

void MpvPlayerItem::applyInterpolationSettings()
{
    if (!m_ready) return;

#ifdef Q_OS_ANDROID
    if (m_frameGenMode == QStringLiteral("tscale-oversample")
        || m_frameGenMode == QStringLiteral("tscale-linear")
        || m_frameGenMode == QStringLiteral("tscale-catmull")) {
        refreshDisplayHz();
        const QString tscale = (m_frameGenMode == QStringLiteral("tscale-linear"))
                                   ? QStringLiteral("linear")
                                   : ((m_frameGenMode == QStringLiteral("tscale-catmull"))
                                          ? QStringLiteral("catmull_rom")
                                          : QStringLiteral("oversample"));
        if (m_displayRefreshHz > 1.0) {
            setProperty(QStringLiteral("display-fps-override"), m_displayRefreshHz);
        }
        setProperty(QStringLiteral("video-sync"), QStringLiteral("display-resample"));
        setProperty(QStringLiteral("interpolation"), true);
        setProperty(QStringLiteral("tscale"), tscale);
        setProperty(QStringLiteral("video-sync-max-video-change"), 5);
    } else {
        setProperty(QStringLiteral("display-fps-override"), 0);
        setProperty(QStringLiteral("video-sync"), QStringLiteral("audio"));
        setProperty(QStringLiteral("interpolation"), false);
        setProperty(QStringLiteral("tscale"), QStringLiteral("oversample"));
    }
#else
    if (m_displayResample && !winAiActive()) {
        setProperty(QStringLiteral("video-sync"), QStringLiteral("display-resample"));
        setProperty(QStringLiteral("interpolation"), true);
        setProperty(QStringLiteral("tscale"), QStringLiteral("oversample"));
    } else {
        setProperty(QStringLiteral("video-sync"), QStringLiteral("audio"));
        setProperty(QStringLiteral("interpolation"), false);
    }
#endif
}

#if defined(Q_OS_ANDROID) || defined(JELLYFIN_TV_HAS_ONNXRUNTIME)
QQuickFramebufferObject::Renderer *MpvPlayerItem::createRenderer() const
{
    auto *self = const_cast<MpvPlayerItem *>(this);
#ifdef Q_OS_ANDROID
    return new AndroidFrameGenRenderer(self, self->mpvController()->mpv());
#else
    return new WinAiRenderer(self, self->mpvController()->mpv());
#endif
}

void MpvPlayerItem::onMpvFrameNeedsRender()
{
    update();
}

void MpvPlayerItem::onRendererReady()
{
#if defined(Q_OS_ANDROID) || defined(JELLYFIN_TV_HAS_ONNXRUNTIME)
    ensureFrameSwappedConnection(window());
#endif
    Q_EMIT ready();
}
#endif

#if defined(Q_OS_ANDROID) || defined(JELLYFIN_TV_HAS_ONNXRUNTIME)
void MpvPlayerItem::onWindowFrameSwapped()
{
    m_swapCounter.fetch_add(1, std::memory_order_relaxed);
    if (m_frameGenLoopActive.load(std::memory_order_acquire) && m_mediaLoaded && !m_paused) {
        update();
    }
}

void MpvPlayerItem::itemChange(ItemChange change, const ItemChangeData &value)
{
    if (change == ItemSceneChange) {
        if (m_frameSwappedConn) {
            disconnect(m_frameSwappedConn);
            m_frameSwappedConn = {};
        }
        ensureFrameSwappedConnection(value.window);
        if (value.window) {
            refreshDisplayHz();
        }
    }
    MpvAbstractItem::itemChange(change, value);
}
#endif

void MpvPlayerItem::setHdrToneMapping(const QString &mode)
{
    m_hdrToneMapping = mode.isEmpty() ? QStringLiteral("auto") : mode;
    if (!m_ready) return;

    if (m_hdrToneMapping == QStringLiteral("bt.2446a-hq")) {
        setProperty(QStringLiteral("tone-mapping"), QStringLiteral("bt.2446a"));
        setProperty(QStringLiteral("hdr-compute-peak"), true);
    } else if (m_hdrToneMapping == QStringLiteral("bt.2446a")) {
        setProperty(QStringLiteral("tone-mapping"), QStringLiteral("bt.2446a"));
        setProperty(QStringLiteral("hdr-compute-peak"), false);
    } else if (m_hdrToneMapping == QStringLiteral("spline-hq")) {
        setProperty(QStringLiteral("tone-mapping"), QStringLiteral("spline"));
        setProperty(QStringLiteral("hdr-compute-peak"), true);
    } else if (m_hdrToneMapping == QStringLiteral("spline")) {
        setProperty(QStringLiteral("tone-mapping"), QStringLiteral("spline"));
        setProperty(QStringLiteral("hdr-compute-peak"), false);
    } else if (m_hdrToneMapping == QStringLiteral("clip")) {
        setProperty(QStringLiteral("tone-mapping"), QStringLiteral("clip"));
        setProperty(QStringLiteral("hdr-compute-peak"), false);
    } else {
        setProperty(QStringLiteral("tone-mapping"), QStringLiteral("auto"));
        setProperty(QStringLiteral("hdr-compute-peak"), QStringLiteral("auto"));
    }
}

void MpvPlayerItem::setPlaybackSpeed(double speed)
{
    const double clamped = qBound(0.25, speed, 4.0);
    if (qFuzzyCompare(m_playbackSpeed, clamped) && m_ready) {
        return;
    }
    m_playbackSpeed = clamped;
    if (m_ready) {
        setProperty(QStringLiteral("speed"), m_playbackSpeed);
    }
    Q_EMIT playbackSpeedChanged();
}

void MpvPlayerItem::setPanscan(double panscan)
{
    const double clamped = qBound(0.0, panscan, 1.0);
    if (qFuzzyCompare(m_panscan + 1.0, clamped + 1.0) && m_ready) {
        return;
    }
    m_panscan = clamped;
    if (m_ready) {
        setProperty(QStringLiteral("panscan"), m_panscan);
    }
    Q_EMIT panscanChanged();
}

QString MpvPlayerItem::resolveShaderDirectory() const
{
#ifdef Q_OS_ANDROID
    const QString writableDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/shaders");
    if (!QFileInfo::exists(writableDir + QStringLiteral("/Anime4K_Clamp_Highlights.glsl"))) {
        QDir().mkpath(writableDir);
        const QDir assetDir(QStringLiteral("assets:/shaders"));
        const QStringList glsls = assetDir.entryList({QStringLiteral("*.glsl")}, QDir::Files);
        for (const QString &f : glsls) {
            const QString dst = writableDir + QLatin1Char('/') + f;
            if (!QFileInfo::exists(dst)) {
                QFile::copy(QStringLiteral("assets:/shaders/") + f, dst);
            }
        }
    }
    if (QFileInfo::exists(writableDir + QStringLiteral("/Anime4K_Clamp_Highlights.glsl"))) {
        return writableDir;
    }
#endif
    const QStringList candidates{
        QCoreApplication::applicationDirPath() + QStringLiteral("/shaders"),
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/jellyfin-tv/shaders"),
        QStringLiteral(JELLYFIN_TV_SHADER_DIR),
    };
    for (const QString &dir : candidates) {
        if (QFileInfo::exists(dir + QStringLiteral("/Anime4K_Clamp_Highlights.glsl"))) {
            return dir;
        }
    }
    return {};
}

QStringList MpvPlayerItem::shaderFilesForProfile(const QString &profile) const
{
    if (profile == QStringLiteral("off")) {
        return {};
    }
    const QString dir = resolveShaderDirectory();
    if (dir.isEmpty()) {
        return {};
    }
    if (profile == QStringLiteral("anime4k-fast")) {
        return {
            dir + QStringLiteral("/Anime4K_Clamp_Highlights.glsl"),
            dir + QStringLiteral("/Anime4K_Restore_CNN_S.glsl"),
            dir + QStringLiteral("/Anime4K_Upscale_CNN_x2_S.glsl"),
            dir + QStringLiteral("/Anime4K_AutoDownscalePre_x2.glsl"),
            dir + QStringLiteral("/Anime4K_Upscale_CNN_x2_S.glsl"),
        };
    }
    // anime4k-hq
    return {
        dir + QStringLiteral("/Anime4K_Clamp_Highlights.glsl"),
        dir + QStringLiteral("/Anime4K_Restore_CNN_M.glsl"),
        dir + QStringLiteral("/Anime4K_Upscale_CNN_x2_M.glsl"),
        dir + QStringLiteral("/Anime4K_AutoDownscalePre_x2.glsl"),
        dir + QStringLiteral("/Anime4K_AutoDownscalePre_x4.glsl"),
        dir + QStringLiteral("/Anime4K_Upscale_CNN_x2_S.glsl"),
    };
}

void MpvPlayerItem::applyShaders()
{
    if (!m_ready) return;
    const QStringList files = shaderFilesForProfile(m_shaderProfile);
    setProperty(QStringLiteral("glsl-shaders"), files.join(QLatin1Char(':')));
}

void MpvPlayerItem::onFileLoaded()
{
    m_mediaLoaded = true;
    m_eofSignaled = false;
    Q_EMIT mediaLoadedChanged();

    if (m_resumeSeekPending && m_resumeSeekTarget > 0.5 && m_mpvReportedPos < m_resumeSeekTarget - 5.0) {
        command(QStringList{QStringLiteral("seek"), QString::number(m_resumeSeekTarget, 'f', 3), QStringLiteral("absolute")});
    }

    if (!m_pendingExtSubPath.isEmpty()) {
        const QString path = m_pendingExtSubPath;
        const QString title = m_pendingExtSubTitle;
        const QString lang = m_pendingExtSubLang;
        m_pendingExtSubPath.clear();
        m_pendingExtSubTitle.clear();
        m_pendingExtSubLang.clear();
        addExternalSubtitle(path, title, lang, true);
    }

    Q_EMIT playbackReady();
}

void MpvPlayerItem::onEndFile(const QString &reason)
{
    if (reason == QStringLiteral("eof") && !m_eofSignaled) {
        m_eofSignaled = true;
        Q_EMIT playbackFinished();
    }
}

void MpvPlayerItem::onPropertyChanged(const QString &property, const QVariant &value)
{
    if (property == QStringLiteral("time-pos")) {
        const double v = value.toDouble();
        m_mpvReportedPos = v;
        if (m_resumeSeekPending) {
            if (v >= m_resumeSeekTarget - 15.0) {
                m_resumeSeekPending = false;
            } else if (m_resumeGuardTimer.isValid() && m_resumeGuardTimer.elapsed() > 4000) {
                m_resumeSeekPending = false;
            } else {
                if (m_mediaLoaded && !m_resumeSeekReissued && m_resumeGuardTimer.isValid() && m_resumeGuardTimer.elapsed() > 250) {
                    m_resumeSeekReissued = true;
                    command(QStringList{QStringLiteral("seek"), QString::number(m_resumeSeekTarget, 'f', 3), QStringLiteral("absolute")});
                }
                return;
            }
        }
        if (!qFuzzyCompare(m_position + 1.0, v + 1.0)) {
            m_position = v;
            Q_EMIT positionChanged();
        }
    } else if (property == QStringLiteral("duration")) {
        const double v = value.toDouble();
        if (!qFuzzyCompare(m_duration + 1.0, v + 1.0)) {
            m_duration = v;
            Q_EMIT durationChanged();
        }
    } else if (property == QStringLiteral("pause")) {
        const bool p = value.toBool();
        if (m_paused != p) {
            m_paused = p;
            Q_EMIT pausedChanged();
        }
    } else if (property == QStringLiteral("eof-reached")) {
        if (value.toBool() && m_mediaLoaded && !m_eofSignaled) {
            m_eofSignaled = true;
            Q_EMIT playbackFinished();
        }
    } else if (property == QStringLiteral("video-params/w")) {
        const int w = value.toInt();
        if (m_videoWidth != w) {
            m_videoWidth = w;
            Q_EMIT videoParamsChanged();
        }
    } else if (property == QStringLiteral("video-params/h")) {
        const int h = value.toInt();
        if (m_videoHeight != h) {
            m_videoHeight = h;
            Q_EMIT videoParamsChanged();
        }
    } else if (property == QStringLiteral("container-fps")) {
        const double fps = value.toDouble();
        if (!qFuzzyCompare(m_containerFps + 1.0, fps + 1.0)) {
            m_containerFps = fps;
            Q_EMIT videoParamsChanged();
        }
    } else if (property == QStringLiteral("aid")) {
        const int aid = value.toInt();
        if (m_currentAid != aid) {
            m_currentAid = aid;
            Q_EMIT tracksChanged();
        }
    } else if (property == QStringLiteral("sid")) {
        const int sid = value.toInt();
        if (m_currentSid != sid) {
            m_currentSid = sid;
            Q_EMIT tracksChanged();
        }
    } else if (property == QStringLiteral("track-list")) {
        rebuildTrackLists(value.toList());
    }
}

void MpvPlayerItem::rebuildTrackLists(const QVariantList &rawTracks)
{
    QVariantList audios;
    QVariantList subs;
    for (const QVariant &tv : rawTracks) {
        const QVariantMap t = tv.toMap();
        const QString type = t.value(QStringLiteral("type")).toString();
        const int id = t.value(QStringLiteral("id")).toInt();
        const QString lang = t.value(QStringLiteral("lang")).toString();
        const QString title = t.value(QStringLiteral("title")).toString();
        const QString codec = t.value(QStringLiteral("codec")).toString();
        const bool selected = t.value(QStringLiteral("selected")).toBool();

        QString label = title;
        if (label.isEmpty()) label = lang.isEmpty() ? QStringLiteral("Track %1").arg(id) : lang.toUpper();
        else if (!lang.isEmpty() && !label.contains(lang, Qt::CaseInsensitive)) {
            label = QStringLiteral("%1 (%2)").arg(label, lang.toUpper());
        }
        if (!codec.isEmpty()) {
            label += QStringLiteral(" [%1]").arg(codec.toUpper());
        }

        QVariantMap item;
        item.insert(QStringLiteral("id"), id);
        item.insert(QStringLiteral("label"), label);
        item.insert(QStringLiteral("lang"), lang);
        item.insert(QStringLiteral("selected"), selected);

        if (type == QStringLiteral("audio")) {
            audios.append(item);
            if (selected) m_currentAid = id;
        } else if (type == QStringLiteral("sub")) {
            subs.append(item);
            if (selected) m_currentSid = id;
        }
    }
    m_audioTracks = audios;
    m_subtitleTracks = subs;
    Q_EMIT tracksChanged();
}
