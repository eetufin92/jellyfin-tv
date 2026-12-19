#include "PlaybackController.hpp"

#include "MpvPlayerItem.hpp"
#include "../core/AppConfig.hpp"
#include "../core/AppPaths.hpp"
#include "../core/JellyfinClient.hpp"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QInputDevice>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>
#include <QtMath>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniObject>
#endif

namespace {

bool detectTouchMobileDevice()
{
#ifdef Q_OS_ANDROID
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid()) {
        return false;
    }

    bool hasTouch = false;
    QJniObject pm = context.callObjectMethod(
        "getPackageManager",
        "()Landroid/content/pm/PackageManager;");
    if (pm.isValid()) {
        QJniObject feature = QJniObject::fromString(QStringLiteral("android.hardware.touchscreen"));
        hasTouch = pm.callMethod<jboolean>(
            "hasSystemFeature",
            "(Ljava/lang/String;)Z",
            feature.object<jstring>());
    }
    if (!hasTouch) {
        const auto devices = QInputDevice::devices();
        for (const QInputDevice *dev : devices) {
            if (dev && dev->type() == QInputDevice::DeviceType::TouchScreen) {
                hasTouch = true;
                break;
            }
        }
    }

    bool isTv = false;
    QJniObject uiServiceName = QJniObject::fromString(QStringLiteral("uimode"));
    QJniObject uiModeMgr = context.callObjectMethod(
        "getSystemService",
        "(Ljava/lang/String;)Ljava/lang/Object;",
        uiServiceName.object<jstring>());
    if (uiModeMgr.isValid()) {
        constexpr jint kUiModeTelevision = 4; // Configuration.UI_MODE_TYPE_TELEVISION
        const jint modeType = uiModeMgr.callMethod<jint>("getCurrentModeType", "()I");
        isTv = (modeType == kUiModeTelevision);
    }
    return hasTouch && !isTv;
#else
    return false;
#endif
}

#ifdef Q_OS_ANDROID
void applyAndroidWindowBrightness(jfloat value)
{
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([value]() {
        QJniObject activity = QNativeInterface::QAndroidApplication::context();
        if (!activity.isValid()) return;
        QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
        if (!window.isValid()) return;
        QJniObject attrs = window.callObjectMethod(
            "getAttributes",
            "()Landroid/view/WindowManager$LayoutParams;");
        if (!attrs.isValid()) return;
        attrs.setField<jfloat>("screenBrightness", value);
        window.callMethod<void>(
            "setAttributes",
            "(Landroid/view/WindowManager$LayoutParams;)V",
            attrs.object());
    });
}

QJniObject androidAudioManager(jint &maxVolumeOut)
{
    maxVolumeOut = 0;
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid()) {
        return {};
    }
    QJniObject serviceName = QJniObject::fromString(QStringLiteral("audio"));
    QJniObject audioMgr = context.callObjectMethod(
        "getSystemService",
        "(Ljava/lang/String;)Ljava/lang/Object;",
        serviceName.object<jstring>());
    if (!audioMgr.isValid()) {
        return {};
    }
    constexpr jint kStreamMusic = 3;
    maxVolumeOut = audioMgr.callMethod<jint>("getStreamMaxVolume", "(I)I", kStreamMusic);
    return audioMgr;
}
#endif

} // namespace

PlaybackController::PlaybackController(AppConfig *config,
                                       JellyfinClient *client,
                                       PresetManager *presets,
                                       QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_client(client)
    , m_presets(presets)
    , m_touchGesturesSupported(detectTouchMobileDevice())
{
    m_progressTimer.setInterval(10000);
    connect(&m_progressTimer, &QTimer::timeout, this, [this]() {
        if (m_active && m_player && m_player->mediaLoaded()) {
            reportProgress(m_player->paused());
        }
    });

    m_upNextTimer.setInterval(1000);
    connect(&m_upNextTimer, &QTimer::timeout, this, [this]() {
        if (!m_showUpNext) {
            m_upNextTimer.stop();
            return;
        }
        if (m_upNextCountdown > 1) {
            --m_upNextCountdown;
            Q_EMIT upNextChanged();
        } else {
            m_upNextTimer.stop();
            if (m_sleepTimerMode == QStringLiteral("episode")) {
                return;
            }
            if (m_config->autoPlayNext()) {
                const int limit = m_config->maxAutoPlayEpisodes();
                if (limit > 0 && m_consecutiveAutoPlays >= limit) {
                    m_showUpNext = false;
                    Q_EMIT upNextChanged();
                    Q_EMIT toastMessage(QStringLiteral("Auto-play paused after %1 consecutive episodes").arg(limit));
                    stop();
                    return;
                }
                const QString nextId = m_nextEpisode.value(QStringLiteral("id")).toString();
                if (!nextId.isEmpty()) {
                    ++m_consecutiveAutoPlays;
                    m_showUpNext = false;
                    Q_EMIT upNextChanged();
                    playItemInternal(nextId, 0.0, QString(), true);
                }
            }
        }
    });

    m_sleepTimer.setInterval(1000);
    connect(&m_sleepTimer, &QTimer::timeout, this, [this]() {
        if (m_sleepTimerMode != QStringLiteral("timed") || !m_active) {
            m_sleepTimer.stop();
            return;
        }
        if (m_sleepTimerRemainingSec > 1) {
            --m_sleepTimerRemainingSec;
            Q_EMIT sleepTimerChanged();
        } else {
            clearSleepTimer();
            Q_EMIT toastMessage(QStringLiteral("Sleep timer ended — playback stopped"));
            stop();
        }
    });

    m_undoToastTimer.setSingleShot(true);
    m_undoToastTimer.setInterval(6000);
    connect(&m_undoToastTimer, &QTimer::timeout, this, [this]() {
        m_showUndoSkipToast = false;
        Q_EMIT segmentPromptChanged();
    });

    m_displaySyncTimer.setSingleShot(true);
    connect(&m_displaySyncTimer, &QTimer::timeout, this, [this]() {
        if (m_waitingForDisplaySync) {
            m_waitingForDisplaySync = false;
            Q_EMIT displaySyncChanged();
        }
        if (m_active && m_player) {
            m_player->setPaused(false);
        }
    });

    if (m_config) {
        connect(m_config, &AppConfig::configChanged, this, [this]() {
            if (m_player) {
                m_player->setHdrToneMapping(m_config->hdrToneMapping());
                m_player->setFrameGenMode(m_config->frameGenMode());
                m_player->setAiFrameGenModel(m_config->aiFrameGenModel());
                m_player->setAiFrameGenMultiplier(m_config->aiFrameGenMultiplier());
                m_player->setAiUpscaleModel(m_config->aiUpscaleModel());
            }
        });
    }

    if (auto *guiApp = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        connect(guiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive && m_keepScreenOn) {
                applyKeepScreenOn(true);
            }
        });
    }
}

PlaybackController::~PlaybackController()
{
    applyKeepScreenOn(false);
}

void PlaybackController::attachPlayer(MpvPlayerItem *player)
{
    if (m_player == player) return;
    m_player = player;
    if (!m_player) return;

    if (m_config) {
        m_player->setHdrToneMapping(m_config->hdrToneMapping());
        m_player->setFrameGenMode(m_config->frameGenMode());
        m_player->setAiFrameGenModel(m_config->aiFrameGenModel());
        m_player->setAiFrameGenMultiplier(m_config->aiFrameGenMultiplier());
        m_player->setAiUpscaleModel(m_config->aiUpscaleModel());
    }

    connect(m_player, &MpvPlayerItem::positionChanged, this, [this]() {
        if (m_active && m_player) {
            evaluatePosition(m_player->position());
        }
    });
    connect(m_player, &MpvPlayerItem::pausedChanged, this, [this]() {
        if (m_active && m_player) {
            reportProgress(m_player->paused());
        }
        Q_EMIT pausedChanged();
    });
    connect(m_player, &MpvPlayerItem::durationChanged, this, [this]() {
        if (m_active && m_player && m_player->duration() > 0.0) {
            m_segments = SegmentMatcher::buildSegments(m_rawSegments,
                                                       m_chapters,
                                                       m_player->duration(),
                                                       m_config->introRegex(),
                                                       m_config->outroRegex());
            m_segmentsVariant.clear();
            for (const MediaSegment &s : m_segments) {
                QVariantMap m;
                m.insert(QStringLiteral("type"), s.type);
                m.insert(QStringLiteral("startSeconds"), s.startSeconds);
                m.insert(QStringLiteral("endSeconds"), s.endSeconds);
                m_segmentsVariant.append(m);
            }
            Q_EMIT segmentsChanged();
        }
    });
    connect(m_player, &MpvPlayerItem::playbackReady, this, [this]() {
        reportStart();
        m_progressTimer.start();
    });
    Q_EMIT playerAttached();
    connect(m_player, &MpvPlayerItem::playbackFinished, this, [this]() {
        if (!m_active) return;
        reportStopped();
        if (m_sleepTimerMode == QStringLiteral("episode")) {
            clearSleepTimer();
            Q_EMIT toastMessage(QStringLiteral("Sleep timer: stopped at end of episode"));
            stop();
            return;
        }
        if (hasNextEpisode() && m_config->autoPlayNext()) {
            const int limit = m_config->maxAutoPlayEpisodes();
            if (limit > 0 && m_consecutiveAutoPlays >= limit) {
                Q_EMIT toastMessage(QStringLiteral("Auto-play paused after %1 consecutive episodes").arg(limit));
                stop();
                return;
            }
            if (!m_showUpNext && !m_upNextDismissed) {
                m_showUpNext = true;
                m_upNextCountdown = 5;
                Q_EMIT upNextChanged();
                m_upNextTimer.start();
            } else if (!m_upNextDismissed) {
                const QString nextId = m_nextEpisode.value(QStringLiteral("id")).toString();
                if (!nextId.isEmpty()) {
                    ++m_consecutiveAutoPlays;
                    m_showUpNext = false;
                    Q_EMIT upNextChanged();
                    playItemInternal(nextId, 0.0, QString(), true);
                }
            }
        } else if (!hasNextEpisode()) {
            stop();
        }
    });
}

void PlaybackController::playItem(const QString &itemId, double resumeOverrideSeconds, const QString &mediaSourceId)
{
    playItemInternal(itemId, resumeOverrideSeconds, mediaSourceId, false);
}

void PlaybackController::playItemInternal(const QString &itemId,
                                          double resumeOverrideSeconds,
                                          const QString &mediaSourceId,
                                          bool automaticAdvance)
{
    if (itemId.isEmpty()) return;
    if (!automaticAdvance) {
        m_consecutiveAutoPlays = 0;
    }
    if (m_active) {
        reportStopped();
    }

    m_active = true;
    m_itemId = itemId;
    m_playSessionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_lastAutoSkippedKey.clear();
    m_showSkipButton = false;
    m_showUndoSkipToast = false;
    m_showUpNext = false;
    m_upNextDismissed = false;
    m_upNextTimer.stop();
    m_displaySyncTimer.stop();
    if (m_waitingForDisplaySync) {
        m_waitingForDisplaySync = false;
        Q_EMIT displaySyncChanged();
    }
    m_nextEpisode.clear();
    m_rawSegments = QJsonArray();
    m_segments.clear();
    m_segmentsVariant.clear();
    Q_EMIT nextEpisodeChanged();
    Q_EMIT upNextChanged();
    Q_EMIT segmentPromptChanged();
    Q_EMIT segmentsChanged();
    Q_EMIT playerOpened();

    const QString detailPath = QStringLiteral("/Items/%1?UserId=%2&Fields=Chapters,MediaSources,Overview,ParentId,SeriesId")
                                   .arg(itemId, m_config->userId());
    m_client->getJson(detailPath, [this, itemId, resumeOverrideSeconds, mediaSourceId](bool ok, const QJsonDocument &doc, int) {
        if (!ok || m_itemId != itemId) {
            if (m_itemId == itemId) {
                Q_EMIT toastMessage(QStringLiteral("Failed to load item metadata"));
                stop();
            }
            return;
        }
        const QJsonObject itemObj = doc.object();
        const QVariantMap itemMap = m_client->itemToMap(itemObj);

        double startSec = resumeOverrideSeconds;
        if (startSec < 0.0) {
            startSec = static_cast<double>(itemMap.value(QStringLiteral("playbackPositionTicks")).toLongLong()) / 10000000.0;
        }

        // Request PlaybackInfo with Direct Play profile
        QJsonObject profile;
        profile.insert(QStringLiteral("MaxStreamingBitrate"), 200000000);
        QJsonArray directPlayProfiles;
        QJsonObject dp;
        dp.insert(QStringLiteral("Type"), QStringLiteral("Video"));
        directPlayProfiles.append(dp);
        profile.insert(QStringLiteral("DirectPlayProfiles"), directPlayProfiles);

        QJsonObject body;
        body.insert(QStringLiteral("UserId"), m_config->userId());
        body.insert(QStringLiteral("EnableDirectPlay"), true);
        body.insert(QStringLiteral("EnableDirectStream"), true);
        body.insert(QStringLiteral("EnableTranscoding"), true);
        body.insert(QStringLiteral("AutoOpenLiveStream"), true);
        body.insert(QStringLiteral("DeviceProfile"), profile);
        if (!mediaSourceId.isEmpty()) {
            body.insert(QStringLiteral("MediaSourceId"), mediaSourceId);
        }

        m_client->resolveLibraryId(itemId, itemMap.value(QStringLiteral("seriesId")).toString(),
                                   [this, itemId, itemObj, itemMap, startSec, mediaSourceId, body](const QString &) {
            if (m_itemId != itemId || !m_active) return;
            m_client->postJson(QStringLiteral("/Items/%1/PlaybackInfo?UserId=%2").arg(itemId, m_config->userId()),
                               body,
                               [this, itemId, itemObj, itemMap, startSec, mediaSourceId](bool pOk, const QJsonDocument &pDoc, int) {
                                   if (!pOk || m_itemId != itemId) {
                                       if (m_itemId == itemId) {
                                           Q_EMIT toastMessage(QStringLiteral("Failed to fetch playback info"));
                                           stop();
                                       }
                                       return;
                                   }
                                   startPlaybackSession(itemObj, pDoc.object(), startSec, mediaSourceId);
                                   fetchMediaSegments(itemId);
                                   fetchNextEpisode(itemMap);
                               });
        });
    });
}

void PlaybackController::startPlaybackSession(const QJsonObject &itemObj,
                                              const QJsonObject &playbackInfo,
                                              double startSeconds,
                                              const QString &preferredSourceId)
{
    const QVariantMap itemMap = m_client->itemToMap(itemObj);
    m_seriesId = itemMap.value(QStringLiteral("seriesId")).toString();
    m_libraryId = itemMap.value(QStringLiteral("libraryId")).toString();
    m_chapters = itemMap.value(QStringLiteral("chapters")).toList();
    m_mediaSources = itemMap.value(QStringLiteral("mediaSources")).toList();
    if (!playbackInfo.value(QStringLiteral("PlaySessionId")).toString().isEmpty()) {
        m_playSessionId = playbackInfo.value(QStringLiteral("PlaySessionId")).toString();
    }

    const QString type = itemMap.value(QStringLiteral("type")).toString();
    if (type == QStringLiteral("Episode")) {
        m_title = itemMap.value(QStringLiteral("seriesName")).toString();
        const int sNum = itemMap.value(QStringLiteral("parentIndexNumber"), -1).toInt();
        const int eNum = itemMap.value(QStringLiteral("indexNumber"), -1).toInt();
        const QString epName = itemMap.value(QStringLiteral("name")).toString();
        m_subtitle = (sNum >= 0 && eNum >= 0)
                         ? QStringLiteral("S%1E%2 • %3").arg(sNum, 2, 10, QLatin1Char('0')).arg(eNum, 2, 10, QLatin1Char('0')).arg(epName)
                         : epName;
    } else {
        m_title = itemMap.value(QStringLiteral("name")).toString();
        const int yr = itemMap.value(QStringLiteral("productionYear"), 0).toInt();
        m_subtitle = yr > 0 ? QString::number(yr) : QString();
    }

    m_rawMediaSources = playbackInfo.value(QStringLiteral("MediaSources")).toArray();
    if (m_rawMediaSources.isEmpty()) {
        Q_EMIT toastMessage(QStringLiteral("No playable media source found"));
        stop();
        return;
    }

    QJsonObject chosenSource = m_rawMediaSources.first().toObject();
    if (!preferredSourceId.isEmpty()) {
        for (const QJsonValue &v : m_rawMediaSources) {
            if (v.toObject().value(QStringLiteral("Id")).toString() == preferredSourceId) {
                chosenSource = v.toObject();
                break;
            }
        }
    }
    m_activeMediaSourceId = chosenSource.value(QStringLiteral("Id")).toString();
    m_activePresetId = m_presets->effectivePresetId(m_seriesId, m_libraryId);

    const ResolvedTracks resolved = m_presets->resolveTracks(chosenSource, m_activePresetId);

    // Build initial segments immediately from chapters while MediaSegments request completes
    const double approxDuration = static_cast<double>(itemMap.value(QStringLiteral("runTimeTicks")).toLongLong()) / 10000000.0;
    m_segments = SegmentMatcher::buildSegments(m_rawSegments,
                                               m_chapters,
                                               approxDuration,
                                               m_config->introRegex(),
                                               m_config->outroRegex());
    m_segmentsVariant.clear();
    for (const MediaSegment &s : m_segments) {
        QVariantMap m;
        m.insert(QStringLiteral("type"), s.type);
        m.insert(QStringLiteral("startSeconds"), s.startSeconds);
        m.insert(QStringLiteral("endSeconds"), s.endSeconds);
        m_segmentsVariant.append(m);
    }

    Q_EMIT stateChanged();
    Q_EMIT segmentsChanged();

    const QString streamUrl = m_client->buildAuthorizedUrl(
        QStringLiteral("/Videos/%1/stream?static=true&MediaSourceId=%2").arg(m_itemId, m_activeMediaSourceId));

    const bool policyActive = (m_config->displayModePolicy() != QStringLiteral("off"));
    const bool expectSyncDelay = (m_displayModeAvailable
                                  && policyActive
                                  && m_config->modeSwitchDelayMs() > 0);
    const bool useResample = m_config->useDisplayResample()
                             && (!m_displayModeAvailable || !policyActive);
    if (expectSyncDelay) {
        m_waitingForDisplaySync = true;
        Q_EMIT displaySyncChanged();
        // Fallback safety so playback never stays paused if mode never switches
        m_displaySyncTimer.start(m_config->modeSwitchDelayMs() + 1500);
    }

    if (resolved.subtitleIsExternal && !resolved.subtitleDeliveryUrl.isEmpty()) {
        // Pre-download selected external subtitle to local file before/as playback opens for instant render
        const QString subDir = AppPaths::subtitleTempDir();
        QDir().mkpath(subDir);
        const QString ext = resolved.subtitleCodec.isEmpty() ? QStringLiteral("srt") : resolved.subtitleCodec;
        const QString localSubPath = QStringLiteral("%1/%2_%3.%4")
                                         .arg(subDir, m_itemId)
                                         .arg(resolved.jellyfinSubtitleIndex)
                                         .arg(ext);
        const QString subUrl = m_client->buildAuthorizedUrl(resolved.subtitleDeliveryUrl);
        QNetworkRequest req{QUrl(subUrl)};
        req.setRawHeader("Authorization", m_client->authHeaderValue().toUtf8());
        QNetworkReply *reply = m_subNam.get(req);
        const QString targetItemId = m_itemId;
        connect(reply, &QNetworkReply::finished, this, [this, reply, localSubPath, targetItemId, streamUrl, startSeconds, resolved, chosenSource, expectSyncDelay, useResample]() {
            const QByteArray bytes = reply->readAll();
            const bool ok = (reply->error() == QNetworkReply::NoError && !bytes.isEmpty());
            reply->deleteLater();
            if (m_itemId != targetItemId || !m_active || !m_player) return;
            QString finalPath;
            if (ok) {
                QFile f(localSubPath);
                if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                    f.write(bytes);
                    f.close();
                    finalPath = localSubPath;
                }
            }
            m_player->setDisplayResample(useResample);
            m_player->setHdrToneMapping(m_config->hdrToneMapping());
            m_player->setFrameGenMode(m_config->frameGenMode());
            m_player->setAiFrameGenModel(m_config->aiFrameGenModel());
            m_player->setAiFrameGenMultiplier(m_config->aiFrameGenMultiplier());
            m_player->setAiUpscaleModel(m_config->aiUpscaleModel());
            m_player->loadMedia(streamUrl, startSeconds, resolved.mpvAid, resolved.mpvSid,
                                finalPath, resolved.subtitleTitle, resolved.subtitleLang,
                                resolved.shaderProfile, expectSyncDelay);
            preloadExternalSubtitles(chosenSource, resolved);
        });
    } else if (m_player) {
        m_player->setDisplayResample(useResample);
        m_player->setHdrToneMapping(m_config->hdrToneMapping());
        m_player->setFrameGenMode(m_config->frameGenMode());
        m_player->setAiFrameGenModel(m_config->aiFrameGenModel());
        m_player->setAiFrameGenMultiplier(m_config->aiFrameGenMultiplier());
        m_player->setAiUpscaleModel(m_config->aiUpscaleModel());
        m_player->loadMedia(streamUrl, startSeconds, resolved.mpvAid, resolved.mpvSid,
                            QString(), QString(), QString(), resolved.shaderProfile, expectSyncDelay);
        preloadExternalSubtitles(chosenSource, resolved);
    }
}

void PlaybackController::setKeepScreenOn(bool on)
{
    if (m_keepScreenOn == on && on == false) {
        return;
    }
    m_keepScreenOn = on;
    applyKeepScreenOn(on);
}

void PlaybackController::applyKeepScreenOn(bool on)
{
#ifdef Q_OS_ANDROID
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([on]() {
        QJniObject activity = QNativeInterface::QAndroidApplication::context();
        if (!activity.isValid()) return;
        QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
        if (!window.isValid()) return;
        constexpr jint kKeepScreenOn = 128; // WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
        if (on) {
            window.callMethod<void>("addFlags", "(I)V", kKeepScreenOn);
        } else {
            window.callMethod<void>("clearFlags", "(I)V", kKeepScreenOn);
        }
    });
#elif defined(Q_OS_WIN)
    if (on) {
        SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
    } else {
        SetThreadExecutionState(ES_CONTINUOUS);
    }
#elif defined(Q_OS_LINUX)
    if (on) {
        if (m_linuxInhibitProc && m_linuxInhibitProc->state() != QProcess::NotRunning) {
            return;
        }
        const QString inhibitBin = QStandardPaths::findExecutable(QStringLiteral("systemd-inhibit"));
        if (!inhibitBin.isEmpty()) {
            if (!m_linuxInhibitProc) {
                m_linuxInhibitProc = new QProcess(this);
            }
            m_linuxInhibitProc->start(
                inhibitBin,
                {QStringLiteral("--what=idle:sleep"),
                 QStringLiteral("--who=jellyfin-tv"),
                 QStringLiteral("--why=Playing video"),
                 QStringLiteral("--mode=block"),
                 QStringLiteral("sh"),
                 QStringLiteral("-c"),
                 QStringLiteral("read _")});
        }
    } else if (m_linuxInhibitProc) {
        if (m_linuxInhibitProc->state() != QProcess::NotRunning) {
            m_linuxInhibitProc->closeWriteChannel();
            if (!m_linuxInhibitProc->waitForFinished(300)) {
                m_linuxInhibitProc->terminate();
                if (!m_linuxInhibitProc->waitForFinished(300)) {
                    m_linuxInhibitProc->kill();
                }
            }
        }
    }
#else
    Q_UNUSED(on)
#endif
}

QString PlaybackController::sleepTimerLabel() const
{
    if (m_sleepTimerMode == QStringLiteral("episode")) {
        return QStringLiteral("End of Ep");
    }
    if (m_sleepTimerMode == QStringLiteral("timed") && m_sleepTimerRemainingSec > 0) {
        const int h = m_sleepTimerRemainingSec / 3600;
        const int m = (m_sleepTimerRemainingSec % 3600) / 60;
        const int s = m_sleepTimerRemainingSec % 60;
        if (h > 0) {
            return QStringLiteral("%1:%2:%3")
                .arg(h)
                .arg(m, 2, 10, QLatin1Char('0'))
                .arg(s, 2, 10, QLatin1Char('0'));
        }
        return QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("Off");
}

void PlaybackController::setSleepTimerMinutes(int minutes)
{
    if (minutes <= 0) {
        clearSleepTimer();
        return;
    }
    m_sleepTimerMode = QStringLiteral("timed");
    m_sleepTimerRemainingSec = minutes * 60;
    m_sleepTimer.start();
    Q_EMIT sleepTimerChanged();
    Q_EMIT toastMessage(QStringLiteral("Sleep timer set for %1 min").arg(minutes));
}

void PlaybackController::setSleepAfterEpisode()
{
    m_sleepTimer.stop();
    m_sleepTimerMode = QStringLiteral("episode");
    m_sleepTimerRemainingSec = 0;
    if (m_showUpNext) {
        m_upNextTimer.stop();
        m_showUpNext = false;
        Q_EMIT upNextChanged();
    }
    Q_EMIT sleepTimerChanged();
    Q_EMIT toastMessage(QStringLiteral("Sleep timer: stop after this episode"));
}

void PlaybackController::clearSleepTimer()
{
    const bool hadTimer = (m_sleepTimerMode != QStringLiteral("off") || m_sleepTimerRemainingSec != 0);
    m_sleepTimer.stop();
    m_sleepTimerMode = QStringLiteral("off");
    m_sleepTimerRemainingSec = 0;
    if (hadTimer) {
        Q_EMIT sleepTimerChanged();
    }
}

void PlaybackController::noteUserActivity()
{
    m_consecutiveAutoPlays = 0;
}

double PlaybackController::getWindowBrightness() const
{
#ifdef Q_OS_ANDROID
    if (m_windowBrightness >= 0.0) {
        return m_windowBrightness;
    }
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    if (!context.isValid()) {
        return 0.5;
    }
    QJniObject resolver = context.callObjectMethod(
        "getContentResolver",
        "()Landroid/content/ContentResolver;");
    if (!resolver.isValid()) {
        return 0.5;
    }
    QJniObject key = QJniObject::fromString(QStringLiteral("screen_brightness"));
    const jint sysVal = QJniObject::callStaticMethod<jint>(
        "android/provider/Settings$System",
        "getInt",
        "(Landroid/content/ContentResolver;Ljava/lang/String;I)I",
        resolver.object(),
        key.object<jstring>(),
        128);
    return qBound(0.05, static_cast<double>(sysVal) / 255.0, 1.0);
#else
    return 1.0;
#endif
}

void PlaybackController::setWindowBrightness(double level)
{
#ifdef Q_OS_ANDROID
    const double clamped = qBound(0.01, level, 1.0);
    m_windowBrightness = clamped;
    applyAndroidWindowBrightness(static_cast<jfloat>(clamped));
#else
    Q_UNUSED(level)
#endif
}

void PlaybackController::resetWindowBrightness()
{
#ifdef Q_OS_ANDROID
    if (m_windowBrightness >= 0.0) {
        m_windowBrightness = -1.0;
        applyAndroidWindowBrightness(-1.0f);
    }
#endif
}

double PlaybackController::getMediaVolume() const
{
#ifdef Q_OS_ANDROID
    jint maxVol = 0;
    QJniObject audioMgr = androidAudioManager(maxVol);
    if (!audioMgr.isValid() || maxVol <= 0) {
        return 1.0;
    }
    constexpr jint kStreamMusic = 3;
    const jint curVol = audioMgr.callMethod<jint>("getStreamVolume", "(I)I", kStreamMusic);
    return qBound(0.0, static_cast<double>(curVol) / static_cast<double>(maxVol), 1.0);
#else
    return 1.0;
#endif
}

void PlaybackController::setMediaVolume(double level)
{
#ifdef Q_OS_ANDROID
    const double clamped = qBound(0.0, level, 1.0);
    jint maxVol = 0;
    QJniObject audioMgr = androidAudioManager(maxVol);
    if (!audioMgr.isValid() || maxVol <= 0) {
        return;
    }
    constexpr jint kStreamMusic = 3;
    const int step = qBound(0, qRound(clamped * maxVol), static_cast<int>(maxVol));
    if (step != m_lastSetVolumeStep) {
        m_lastSetVolumeStep = step;
        audioMgr.callMethod<void>("setStreamVolume", "(III)V", kStreamMusic, static_cast<jint>(step), 0);
    }
#else
    Q_UNUSED(level)
#endif
}

void PlaybackController::preloadExternalSubtitles(const QJsonObject &mediaSource, const ResolvedTracks &selected)
{
    if (!m_player) return;
    const QJsonArray streams = mediaSource.value(QStringLiteral("MediaStreams")).toArray();
    for (const QJsonValue &sv : streams) {
        const QJsonObject s = sv.toObject();
        if (s.value(QStringLiteral("Type")).toString() != QStringLiteral("Subtitle")) continue;
        if (!s.value(QStringLiteral("IsExternal")).toBool(false)) continue;
        const int idx = s.value(QStringLiteral("Index")).toInt(-1);
        if (idx == selected.jellyfinSubtitleIndex) continue; // Already loaded as primary

        const QString deliv = s.value(QStringLiteral("DeliveryUrl")).toString();
        if (deliv.isEmpty()) continue;

        const QString codec = s.value(QStringLiteral("Codec")).toString(QStringLiteral("srt"));
        const QString lang = s.value(QStringLiteral("Language")).toString();
        const QString title = s.value(QStringLiteral("Title")).toString();
        const QString subDir = AppPaths::subtitleTempDir();
        QDir().mkpath(subDir);
        const QString localPath = QStringLiteral("%1/%2_%3.%4").arg(subDir, m_itemId).arg(idx).arg(codec);

        QNetworkRequest req{QUrl(m_client->buildAuthorizedUrl(deliv))};
        req.setRawHeader("Authorization", m_client->authHeaderValue().toUtf8());
        QNetworkReply *reply = m_subNam.get(req);
        const QString targetItemId = m_itemId;
        connect(reply, &QNetworkReply::finished, this, [this, reply, localPath, title, lang, targetItemId]() {
            const QByteArray data = reply->readAll();
            const bool ok = (reply->error() == QNetworkReply::NoError && !data.isEmpty());
            reply->deleteLater();
            if (!ok || m_itemId != targetItemId || !m_active || !m_player) return;
            QFile f(localPath);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                f.write(data);
                f.close();
                m_player->addExternalSubtitle(localPath, title, lang, false);
            }
        });
    }
}

void PlaybackController::fetchMediaSegments(const QString &itemId)
{
    m_client->getJson(QStringLiteral("/MediaSegments/%1").arg(itemId), [this, itemId](bool ok, const QJsonDocument &doc, int) {
        if (!ok || m_itemId != itemId) return;
        m_rawSegments = doc.object().value(QStringLiteral("Items")).toArray();
        const double dur = (m_player && m_player->duration() > 0.0) ? m_player->duration() : 0.0;
        m_segments = SegmentMatcher::buildSegments(m_rawSegments,
                                                   m_chapters,
                                                   dur,
                                                   m_config->introRegex(),
                                                   m_config->outroRegex());
        m_segmentsVariant.clear();
        for (const MediaSegment &s : m_segments) {
            QVariantMap m;
            m.insert(QStringLiteral("type"), s.type);
            m.insert(QStringLiteral("startSeconds"), s.startSeconds);
            m.insert(QStringLiteral("endSeconds"), s.endSeconds);
            m_segmentsVariant.append(m);
        }
        Q_EMIT segmentsChanged();
    });
}

void PlaybackController::fetchNextEpisode(const QVariantMap &itemMap)
{
    if (itemMap.value(QStringLiteral("type")).toString() != QStringLiteral("Episode")) {
        return;
    }
    const QString sId = itemMap.value(QStringLiteral("seriesId")).toString();
    const QString currentId = itemMap.value(QStringLiteral("id")).toString();
    if (sId.isEmpty()) return;

    m_client->getJson(QStringLiteral("/Shows/%1/Episodes?UserId=%2&Fields=PrimaryImageAspectRatio,Overview,UserData")
                          .arg(sId, m_config->userId()),
                      [this, currentId](bool ok, const QJsonDocument &doc, int) {
                          if (!ok || m_itemId != currentId) return;
                          const QJsonArray eps = doc.object().value(QStringLiteral("Items")).toArray();
                          for (int i = 0; i < eps.size(); ++i) {
                              if (eps.at(i).toObject().value(QStringLiteral("Id")).toString() == currentId) {
                                  if (i + 1 < eps.size()) {
                                      m_nextEpisode = m_client->itemToMap(eps.at(i + 1).toObject());
                                      Q_EMIT nextEpisodeChanged();
                                  }
                                  break;
                              }
                          }
                      });
}

void PlaybackController::evaluatePosition(double posSeconds)
{
    const MediaSegment active = SegmentMatcher::activeSegmentAt(m_segments, posSeconds);

    if (!active.type.isEmpty()) {
        const QString segKey = QStringLiteral("%1:%2").arg(active.type).arg(active.startSeconds, 0, 'f', 1);
        const bool isIntro = active.type.compare(QStringLiteral("Intro"), Qt::CaseInsensitive) == 0;
        const bool isOutro = active.type.compare(QStringLiteral("Outro"), Qt::CaseInsensitive) == 0;

        if (isIntro && m_config->autoSkipIntro() && m_lastAutoSkippedKey != segKey) {
            m_lastAutoSkippedKey = segKey;
            m_undoTargetSeconds = posSeconds;
            m_showUndoSkipToast = true;
            m_showSkipButton = false;
            m_activeSegmentType.clear();
            Q_EMIT segmentPromptChanged();
            m_undoToastTimer.start();
            if (m_player) {
                m_player->seekAbsolute(active.endSeconds);
            }
            return;
        }

        if (isOutro && hasNextEpisode() && !m_upNextDismissed && !m_showUpNext
            && m_sleepTimerMode != QStringLiteral("episode")) {
            m_showUpNext = true;
            m_upNextCountdown = m_config->nextUpCountdownSec();
            Q_EMIT upNextChanged();
            m_upNextTimer.start();
        }

        const bool shouldPrompt = !isOutro || !hasNextEpisode();
        if (shouldPrompt && (m_activeSegmentType != active.type || !m_showSkipButton)) {
            m_activeSegmentType = active.type;
            m_activeSegmentEnd = active.endSeconds;
            m_showSkipButton = true;
            Q_EMIT segmentPromptChanged();
        }
    } else if (m_showSkipButton) {
        m_showSkipButton = false;
        m_activeSegmentType.clear();
        Q_EMIT segmentPromptChanged();
    }

    // Fallback Up Next trigger during final 25s if no Outro segment existed
    if (m_player && m_player->duration() > 120.0 && hasNextEpisode() && !m_upNextDismissed && !m_showUpNext
        && m_sleepTimerMode != QStringLiteral("episode")) {
        const double remaining = m_player->duration() - posSeconds;
        if (remaining > 0.5 && remaining <= 25.0) {
            m_showUpNext = true;
            m_upNextCountdown = qMin(m_config->nextUpCountdownSec(), qMax(3, static_cast<int>(remaining)));
            Q_EMIT upNextChanged();
            m_upNextTimer.start();
        }
    }
}

void PlaybackController::switchMediaSource(const QString &mediaSourceId)
{
    if (!m_active || mediaSourceId.isEmpty() || mediaSourceId == m_activeMediaSourceId) return;
    const double pos = m_player ? m_player->position() : 0.0;
    playItem(m_itemId, pos, mediaSourceId);
}

void PlaybackController::applyPresetNow(const QString &presetId, bool saveForSeries)
{
    if (presetId.isEmpty()) return;
    m_activePresetId = presetId;
    if (saveForSeries && !m_seriesId.isEmpty()) {
        m_presets->setSeriesOverride(m_seriesId, presetId);
        Q_EMIT toastMessage(QStringLiteral("Saved preset \"%1\" for this series").arg(m_presets->presetName(presetId)));
    }
    if (!m_active) return;

    QJsonObject sourceObj;
    for (const QJsonValue &v : m_rawMediaSources) {
        if (v.toObject().value(QStringLiteral("Id")).toString() == m_activeMediaSourceId) {
            sourceObj = v.toObject();
            break;
        }
    }
    const ResolvedTracks resolved = m_presets->resolveTracks(sourceObj, presetId);
    if (m_player) {
        if (resolved.mpvAid > 0) m_player->selectAudioTrack(resolved.mpvAid);
        if (!resolved.subtitleIsExternal) m_player->selectSubtitleTrack(resolved.mpvSid);
        m_player->setShaderProfile(resolved.shaderProfile);
    }
    Q_EMIT stateChanged();
}

void PlaybackController::skipActiveSegment()
{
    if (!m_showSkipButton || !m_player) return;
    m_undoTargetSeconds = m_player->position();
    m_showUndoSkipToast = true;
    m_showSkipButton = false;
    m_activeSegmentType.clear();
    Q_EMIT segmentPromptChanged();
    m_undoToastTimer.start();
    m_player->seekAbsolute(m_activeSegmentEnd);
}

void PlaybackController::undoLastSkip()
{
    if (!m_showUndoSkipToast || !m_player) return;
    m_undoToastTimer.stop();
    m_showUndoSkipToast = false;
    Q_EMIT segmentPromptChanged();
    m_player->seekAbsolute(m_undoTargetSeconds);
}

void PlaybackController::playNextEpisode()
{
    const QString nextId = m_nextEpisode.value(QStringLiteral("id")).toString();
    if (nextId.isEmpty()) return;
    m_upNextTimer.stop();
    m_showUpNext = false;
    Q_EMIT upNextChanged();
    playItemInternal(nextId, 0.0, QString(), false);
}

void PlaybackController::dismissUpNext()
{
    m_upNextTimer.stop();
    m_showUpNext = false;
    m_upNextDismissed = true;
    Q_EMIT upNextChanged();
}

void PlaybackController::jumpToChapter(int index)
{
    if (!m_player || index < 0 || index >= m_chapters.size()) return;
    const double sec = m_chapters.at(index).toMap().value(QStringLiteral("startSeconds")).toDouble();
    m_player->seekAbsolute(sec);
}

void PlaybackController::handleDisplayModeSwitched(const QString &, int delayMs)
{
    if (!m_active || !m_player || delayMs <= 0) {
        return;
    }
    m_player->setPaused(true);
    if (!m_waitingForDisplaySync) {
        m_waitingForDisplaySync = true;
        Q_EMIT displaySyncChanged();
    }
    m_displaySyncTimer.start(delayMs);
}

void PlaybackController::handleDisplayModeNoSwitch()
{
    if (!m_waitingForDisplaySync) {
        return;
    }
    m_displaySyncTimer.stop();
    m_waitingForDisplaySync = false;
    Q_EMIT displaySyncChanged();
    if (m_active && m_player) {
        m_player->setPaused(false);
    }
}

void PlaybackController::stop()
{
    m_progressTimer.stop();
    m_upNextTimer.stop();
    m_undoToastTimer.stop();
    m_displaySyncTimer.stop();
    m_consecutiveAutoPlays = 0;
    clearSleepTimer();
    setKeepScreenOn(false);
    if (m_waitingForDisplaySync) {
        m_waitingForDisplaySync = false;
        Q_EMIT displaySyncChanged();
    }
    if (m_active) {
        reportStopped();
    }
    m_active = false;
    m_showSkipButton = false;
    m_showUndoSkipToast = false;
    m_showUpNext = false;
    if (m_player) {
        m_player->stopMedia();
    }
    Q_EMIT stateChanged();
    Q_EMIT segmentPromptChanged();
    Q_EMIT upNextChanged();
    Q_EMIT playerClosed();
    m_client->fetchHome();
}

void PlaybackController::reportStart()
{
    if (m_itemId.isEmpty()) return;
    QJsonObject body;
    body.insert(QStringLiteral("ItemId"), m_itemId);
    body.insert(QStringLiteral("MediaSourceId"), m_activeMediaSourceId);
    body.insert(QStringLiteral("PlaySessionId"), m_playSessionId);
    body.insert(QStringLiteral("PlayMethod"), QStringLiteral("DirectPlay"));
    body.insert(QStringLiteral("CanSeek"), true);
    if (m_player) {
        body.insert(QStringLiteral("PositionTicks"), static_cast<qint64>(m_player->position() * 10000000.0));
    }
    m_client->postJson(QStringLiteral("/Sessions/Playing"), body, [](bool, const QJsonDocument &, int) {});
}

void PlaybackController::reportProgress(bool isPaused)
{
    if (m_itemId.isEmpty() || !m_player) return;
    QJsonObject body;
    body.insert(QStringLiteral("ItemId"), m_itemId);
    body.insert(QStringLiteral("MediaSourceId"), m_activeMediaSourceId);
    body.insert(QStringLiteral("PlaySessionId"), m_playSessionId);
    body.insert(QStringLiteral("PlayMethod"), QStringLiteral("DirectPlay"));
    body.insert(QStringLiteral("IsPaused"), isPaused);
    body.insert(QStringLiteral("CanSeek"), true);
    body.insert(QStringLiteral("PositionTicks"), static_cast<qint64>(m_player->position() * 10000000.0));
    m_client->postJson(QStringLiteral("/Sessions/Playing/Progress"), body, [](bool, const QJsonDocument &, int) {});
}

void PlaybackController::reportStopped()
{
    if (m_itemId.isEmpty()) return;
    QJsonObject body;
    body.insert(QStringLiteral("ItemId"), m_itemId);
    body.insert(QStringLiteral("MediaSourceId"), m_activeMediaSourceId);
    body.insert(QStringLiteral("PlaySessionId"), m_playSessionId);
    if (m_player) {
        body.insert(QStringLiteral("PositionTicks"), static_cast<qint64>(m_player->position() * 10000000.0));
    }
    m_client->postJson(QStringLiteral("/Sessions/Playing/Stopped"), body, [](bool, const QJsonDocument &, int) {});
}
