#include "AppConfig.hpp"
#include "AppPaths.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>

AppConfig::AppConfig(const QString &configPath, QObject *parent)
    : QObject(parent)
    , m_configPath(configPath)
{
    if (m_configPath.isEmpty()) {
        m_configPath = AppPaths::configDir() + QStringLiteral("/config.json");
    }
    load();
}

QString AppConfig::configFilePath() const
{
    return m_configPath;
}

static QString normalizeUrl(const QString &raw)
{
    QString u = raw.trimmed();
    while (u.endsWith(QLatin1Char('/'))) {
        u.chop(1);
    }
    if (!u.isEmpty() && !u.startsWith(QStringLiteral("http://")) && !u.startsWith(QStringLiteral("https://"))) {
        u.prepend(QStringLiteral("http://"));
    }
    return u;
}

void AppConfig::setServerUrl(const QString &url)
{
    const QString norm = normalizeUrl(url);
    if (m_serverUrl == norm) {
        return;
    }
    m_serverUrl = norm;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setSession(const QString &serverUrl, const QString &accessToken, const QString &userId, const QString &username)
{
    m_serverUrl = normalizeUrl(serverUrl);
    m_accessToken = accessToken;
    m_userId = userId;
    m_username = username;
    save();
    Q_EMIT configChanged();
}

void AppConfig::clearSession()
{
    m_accessToken.clear();
    m_userId.clear();
    m_username.clear();
    save();
    Q_EMIT configChanged();
}

void AppConfig::setAutoSkipIntro(bool enabled)
{
    if (m_autoSkipIntro == enabled) return;
    m_autoSkipIntro = enabled;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setAutoPlayNext(bool enabled)
{
    if (m_autoPlayNext == enabled) return;
    m_autoPlayNext = enabled;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setNextUpCountdownSec(int seconds)
{
    const int clamped = qBound(3, seconds, 30);
    if (m_nextUpCountdownSec == clamped) return;
    m_nextUpCountdownSec = clamped;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setMaxAutoPlayEpisodes(int count)
{
    const int clean = (count <= 0) ? 0 : qBound(1, count, 20);
    if (m_maxAutoPlayEpisodes == clean) return;
    m_maxAutoPlayEpisodes = clean;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setSeekStepSec(int seconds)
{
    const int clamped = qBound(5, seconds, 60);
    if (m_seekStepSec == clamped) return;
    m_seekStepSec = clamped;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setDisplayModePolicy(const QString &policy)
{
    QString clean = QStringLiteral("cinema");
    if (policy == QStringLiteral("off")) clean = QStringLiteral("off");
    else if (policy == QStringLiteral("refresh")) clean = QStringLiteral("refresh");
    if (m_displayModePolicy == clean) return;
    m_displayModePolicy = clean;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setModeSwitchDelayMs(int delayMs)
{
    const int clamped = qBound(0, delayMs, 10000);
    if (m_modeSwitchDelayMs == clamped) return;
    m_modeSwitchDelayMs = clamped;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setUseDisplayResample(bool enabled)
{
    if (m_useDisplayResample == enabled) return;
    m_useDisplayResample = enabled;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setIntroRegex(const QString &pattern)
{
    if (m_introRegex == pattern) return;
    m_introRegex = pattern;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setOutroRegex(const QString &pattern)
{
    if (m_outroRegex == pattern) return;
    m_outroRegex = pattern;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setUiScaleMultiplier(double scale)
{
    const double clamped = qBound(0.6, scale, 2.0);
    if (qFuzzyCompare(m_uiScaleMultiplier, clamped)) return;
    m_uiScaleMultiplier = clamped;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setHideWatchedEpisodes(bool hide)
{
    if (m_hideWatchedEpisodes == hide) return;
    m_hideWatchedEpisodes = hide;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setLosslessScalingMode(const QString &mode)
{
    QString clean = mode;
    if (clean != QStringLiteral("borderless") && clean != QStringLiteral("auto")) {
        clean = QStringLiteral("off");
    }
    if (m_losslessScalingMode == clean) return;
    m_losslessScalingMode = clean;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setHdrToneMapping(const QString &mode)
{
    static const QStringList valid{
        QStringLiteral("auto"),
        QStringLiteral("bt.2446a"),
        QStringLiteral("bt.2446a-hq"),
        QStringLiteral("spline"),
        QStringLiteral("spline-hq"),
        QStringLiteral("clip"),
    };
    const QString clean = valid.contains(mode) ? mode : QStringLiteral("auto");
    if (m_hdrToneMapping == clean) return;
    m_hdrToneMapping = clean;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setTouchGesturesEnabled(bool enabled)
{
    if (m_touchGesturesEnabled == enabled) return;
    m_touchGesturesEnabled = enabled;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setWindowMode(const QString &mode)
{
    const QString clean = (mode == QStringLiteral("windowed")) ? QStringLiteral("windowed") : QStringLiteral("fullscreen");
    if (m_windowMode == clean) return;
    m_windowMode = clean;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setFrameGenMode(const QString &mode)
{
    static const QStringList valid{
        QStringLiteral("off"),
        QStringLiteral("tscale-oversample"),
        QStringLiteral("tscale-linear"),
        QStringLiteral("tscale-catmull"),
    };
    const QString clean = valid.contains(mode) ? mode : QStringLiteral("tscale-oversample");
    if (m_frameGenMode == clean) return;
    m_frameGenMode = clean;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setAiModelsDir(const QString &dir)
{
    const QString clean = dir.trimmed();
    if (m_aiModelsDir == clean) return;
    m_aiModelsDir = clean;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setAiFrameGenModel(const QString &model)
{
    const QString clean = model.trimmed();
    if (m_aiFrameGenModel == clean) return;
    m_aiFrameGenModel = clean;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setAiFrameGenMultiplier(int multiplier)
{
    const int clamped = qBound(2, multiplier, 4);
    if (m_aiFrameGenMultiplier == clamped) return;
    m_aiFrameGenMultiplier = clamped;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setAiUpscaleModel(const QString &model)
{
    const QString clean = model.trimmed();
    if (m_aiUpscaleModel == clean) return;
    m_aiUpscaleModel = clean;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setDisplayDefaultOutput(const QString &output)
{
    const QString clean = output.trimmed();
    if (m_displayDefaultOutput == clean) return;
    m_displayDefaultOutput = clean;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setDisplayFallbackMode(const QString &mode)
{
    const QString clean = mode.trimmed();
    if (m_displayFallbackMode == clean) return;
    m_displayFallbackMode = clean;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setDisplayIgnoredOutputs(const QStringList &prefixes)
{
    QStringList clean;
    for (const QString &p : prefixes) {
        const QString t = p.trimmed();
        if (!t.isEmpty() && !clean.contains(t)) clean.append(t);
    }
    if (m_displayIgnoredOutputs == clean) return;
    m_displayIgnoredOutputs = clean;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setDisplayIgnoredOutputsText(const QString &csv)
{
    setDisplayIgnoredOutputs(csv.split(QLatin1Char(','), Qt::SkipEmptyParts));
}

void AppConfig::setDisplaySplitStateFile(const QString &fileName)
{
    const QString clean = fileName.trimmed();
    if (m_displaySplitStateFile == clean) return;
    m_displaySplitStateFile = clean;
    save();
    Q_EMIT configChanged();
}

QString AppConfig::displayDesktopModeForOutput(const QString &output) const
{
    return m_displayDesktopModes.value(output).toString();
}

void AppConfig::setDisplayDesktopModeForOutput(const QString &output, const QString &mode)
{
    const QString cleanOut = output.trimmed();
    const QString cleanMode = mode.trimmed();
    if (cleanOut.isEmpty() || cleanMode.isEmpty()) return;
    if (m_displayDesktopModes.value(cleanOut).toString() == cleanMode) return;
    m_displayDesktopModes.insert(cleanOut, cleanMode);
    save();
    Q_EMIT configChanged();
}

void AppConfig::clearDisplayDesktopModes()
{
    if (m_displayDesktopModes.isEmpty()) return;
    m_displayDesktopModes.clear();
    save();
    Q_EMIT configChanged();
}

void AppConfig::setDisplayAvoidDci4k(bool avoid)
{
    if (m_displayAvoidDci4k == avoid) return;
    m_displayAvoidDci4k = avoid;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setDisplayMinHealthyHz(int hz)
{
    const int clamped = qBound(0, hz, 240);
    if (m_displayMinHealthyHz == clamped) return;
    m_displayMinHealthyHz = clamped;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setDisplayMaxDesktopHz(int hz)
{
    const int clamped = qBound(24, hz, 360);
    if (m_displayMaxDesktopHz == clamped) return;
    m_displayMaxDesktopHz = clamped;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setDisplayCinema4kMinHeight(int height)
{
    const int clamped = qBound(480, height, 4320);
    if (m_displayCinema4kMinHeight == clamped) return;
    m_displayCinema4kMinHeight = clamped;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setDisplayCinemaHdMode(const QString &mode)
{
    const QString clean = mode.trimmed();
    if (clean.isEmpty() || m_displayCinemaHdMode == clean) return;
    m_displayCinemaHdMode = clean;
    save();
    Q_EMIT configChanged();
}

void AppConfig::setDisplayCinemaUhdMode(const QString &mode)
{
    const QString clean = mode.trimmed();
    if (clean.isEmpty() || m_displayCinemaUhdMode == clean) return;
    m_displayCinemaUhdMode = clean;
    save();
    Q_EMIT configChanged();
}

void AppConfig::resetDisplayDefaults()
{
    m_displayDefaultOutput = QStringLiteral("DP-1");
    m_displayFallbackMode = QStringLiteral("2560x1440@119.998Hz");
    m_displayIgnoredOutputs = QStringList{QStringLiteral("HEADLESS")};
    m_displaySplitStateFile = QStringLiteral("sway_split_state");
    m_displayDesktopModes.clear();
    m_displayAvoidDci4k = true;
    m_displayMinHealthyHz = 49;
    m_displayMaxDesktopHz = 125;
    m_displayCinema4kMinHeight = 1440;
    m_displayCinemaHdMode = QStringLiteral("1920x1080");
    m_displayCinemaUhdMode = QStringLiteral("3840x2160");
    save();
    Q_EMIT configChanged();
}

bool AppConfig::load()
{
    QFile file(m_configPath);
    if (!file.exists()) {
        m_deviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        return save();
    }
    if (!file.open(QIODevice::ReadOnly)) {
        m_deviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        return false;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    const QJsonObject obj = doc.object();

    m_serverUrl = normalizeUrl(obj.value(QStringLiteral("serverUrl")).toString());
    m_accessToken = obj.value(QStringLiteral("accessToken")).toString();
    m_userId = obj.value(QStringLiteral("userId")).toString();
    m_username = obj.value(QStringLiteral("username")).toString();
    m_deviceId = obj.value(QStringLiteral("deviceId")).toString();
    if (m_deviceId.isEmpty()) {
        m_deviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    }

    m_autoSkipIntro = obj.value(QStringLiteral("autoSkipIntro")).toBool(true);
    m_autoPlayNext = obj.value(QStringLiteral("autoPlayNext")).toBool(true);
    m_nextUpCountdownSec = qBound(3, obj.value(QStringLiteral("nextUpCountdownSec")).toInt(10), 30);
    const int rawMaxAuto = obj.value(QStringLiteral("maxAutoPlayEpisodes")).toInt(3);
    m_maxAutoPlayEpisodes = (rawMaxAuto <= 0) ? 0 : qBound(1, rawMaxAuto, 20);
    m_seekStepSec = qBound(5, obj.value(QStringLiteral("seekStepSec")).toInt(10), 60);
#ifdef Q_OS_WIN
    const QString defaultDisplayPolicy = QStringLiteral("off");
#else
    const QString defaultDisplayPolicy = QStringLiteral("cinema");
#endif
    m_displayModePolicy = obj.value(QStringLiteral("displayModePolicy")).toString(defaultDisplayPolicy);
    if (m_displayModePolicy != QStringLiteral("off") && m_displayModePolicy != QStringLiteral("refresh")) {
        m_displayModePolicy = QStringLiteral("cinema");
    }
    m_modeSwitchDelayMs = qBound(0, obj.value(QStringLiteral("modeSwitchDelayMs")).toInt(2000), 10000);
    m_useDisplayResample = obj.value(QStringLiteral("useDisplayResample")).toBool(true);
    m_introRegex = obj.value(QStringLiteral("introRegex")).toString(m_introRegex);
    m_outroRegex = obj.value(QStringLiteral("outroRegex")).toString(m_outroRegex);
#ifdef Q_OS_ANDROID
    constexpr double kDefaultScale = 1.0;
    const QString defaultToneMap = QStringLiteral("bt.2446a-hq");
#else
    constexpr double kDefaultScale = 1.45;
    const QString defaultToneMap = QStringLiteral("auto");
#endif
    m_uiScaleMultiplier = qBound(0.6, obj.value(QStringLiteral("uiScaleMultiplier")).toDouble(kDefaultScale), 2.0);
    m_hideWatchedEpisodes = obj.value(QStringLiteral("hideWatchedEpisodes")).toBool(false);
    m_losslessScalingMode = obj.value(QStringLiteral("losslessScalingMode")).toString(QStringLiteral("off"));
    if (m_losslessScalingMode != QStringLiteral("borderless") && m_losslessScalingMode != QStringLiteral("auto")) {
        m_losslessScalingMode = QStringLiteral("off");
    }
    m_hdrToneMapping = obj.value(QStringLiteral("hdrToneMapping")).toString(defaultToneMap);
    m_touchGesturesEnabled = obj.value(QStringLiteral("touchGesturesEnabled")).toBool(true);
    m_windowMode = (obj.value(QStringLiteral("windowMode")).toString(QStringLiteral("fullscreen")) == QStringLiteral("windowed"))
                       ? QStringLiteral("windowed")
                       : QStringLiteral("fullscreen");
#ifdef Q_OS_ANDROID
    const QString defaultFrameGen = QStringLiteral("tscale-oversample");
#else
    const QString defaultFrameGen = QStringLiteral("off");
#endif
    const QString fg = obj.value(QStringLiteral("frameGenMode")).toString(defaultFrameGen);
    static const QStringList validFg{
        QStringLiteral("off"),
        QStringLiteral("tscale-oversample"),
        QStringLiteral("tscale-linear"),
        QStringLiteral("tscale-catmull"),
    };
    if (fg == QStringLiteral("gpu-2x") || fg == QStringLiteral("gpu-smooth")) {
        m_frameGenMode = QStringLiteral("tscale-oversample");
    } else {
        m_frameGenMode = validFg.contains(fg) ? fg : defaultFrameGen;
    }
    m_aiModelsDir = obj.value(QStringLiteral("aiModelsDir")).toString();
    m_aiFrameGenModel = obj.value(QStringLiteral("aiFrameGenModel")).toString();
    m_aiFrameGenMultiplier = qBound(2, obj.value(QStringLiteral("aiFrameGenMultiplier")).toInt(2), 4);
    m_aiUpscaleModel = obj.value(QStringLiteral("aiUpscaleModel")).toString();

    const bool missingDisplaySchema = !obj.contains(QStringLiteral("displayAvoidDci4k"))
                                      || !obj.contains(QStringLiteral("displayIgnoredOutputs"));

    m_displayDefaultOutput = obj.value(QStringLiteral("displayDefaultOutput")).toString(QStringLiteral("DP-1")).trimmed();
    if (m_displayDefaultOutput.isEmpty()) m_displayDefaultOutput = QStringLiteral("DP-1");
    m_displayFallbackMode = obj.value(QStringLiteral("displayFallbackMode")).toString(QStringLiteral("2560x1440@119.998Hz")).trimmed();
    if (m_displayFallbackMode.isEmpty()) m_displayFallbackMode = QStringLiteral("2560x1440@119.998Hz");

    if (obj.contains(QStringLiteral("displayIgnoredOutputs")) && obj.value(QStringLiteral("displayIgnoredOutputs")).isArray()) {
        QStringList prefixes;
        const QJsonArray arr = obj.value(QStringLiteral("displayIgnoredOutputs")).toArray();
        for (const QJsonValue &v : arr) {
            const QString s = v.toString().trimmed();
            if (!s.isEmpty() && !prefixes.contains(s)) prefixes.append(s);
        }
        m_displayIgnoredOutputs = prefixes;
    } else {
        m_displayIgnoredOutputs = QStringList{QStringLiteral("HEADLESS")};
    }

    if (obj.contains(QStringLiteral("displaySplitStateFile"))) {
        m_displaySplitStateFile = obj.value(QStringLiteral("displaySplitStateFile")).toString().trimmed();
    } else {
        m_displaySplitStateFile = QStringLiteral("sway_split_state");
    }

    m_displayDesktopModes.clear();
    if (obj.value(QStringLiteral("displayDesktopModes")).isObject()) {
        const QJsonObject dmObj = obj.value(QStringLiteral("displayDesktopModes")).toObject();
        for (auto it = dmObj.begin(); it != dmObj.end(); ++it) {
            const QString val = it.value().toString().trimmed();
            if (!it.key().trimmed().isEmpty() && !val.isEmpty()) {
                m_displayDesktopModes.insert(it.key().trimmed(), val);
            }
        }
    }

    m_displayAvoidDci4k = obj.value(QStringLiteral("displayAvoidDci4k")).toBool(true);
    m_displayMinHealthyHz = qBound(0, obj.value(QStringLiteral("displayMinHealthyHz")).toInt(49), 240);
    m_displayMaxDesktopHz = qBound(24, obj.value(QStringLiteral("displayMaxDesktopHz")).toInt(125), 360);
    m_displayCinema4kMinHeight = qBound(480, obj.value(QStringLiteral("displayCinema4kMinHeight")).toInt(1440), 4320);
    m_displayCinemaHdMode = obj.value(QStringLiteral("displayCinemaHdMode")).toString(QStringLiteral("1920x1080")).trimmed();
    if (m_displayCinemaHdMode.isEmpty()) m_displayCinemaHdMode = QStringLiteral("1920x1080");
    m_displayCinemaUhdMode = obj.value(QStringLiteral("displayCinemaUhdMode")).toString(QStringLiteral("3840x2160")).trimmed();
    if (m_displayCinemaUhdMode.isEmpty()) m_displayCinemaUhdMode = QStringLiteral("3840x2160");

    if (missingDisplaySchema) {
        save();
    }
    return true;
}

bool AppConfig::save() const
{
    const QFileInfo fi(m_configPath);
    QDir().mkpath(fi.absolutePath());

    QJsonObject obj;
    obj.insert(QStringLiteral("serverUrl"), m_serverUrl);
    obj.insert(QStringLiteral("accessToken"), m_accessToken);
    obj.insert(QStringLiteral("userId"), m_userId);
    obj.insert(QStringLiteral("username"), m_username);
    obj.insert(QStringLiteral("deviceId"), m_deviceId);
    obj.insert(QStringLiteral("autoSkipIntro"), m_autoSkipIntro);
    obj.insert(QStringLiteral("autoPlayNext"), m_autoPlayNext);
    obj.insert(QStringLiteral("nextUpCountdownSec"), m_nextUpCountdownSec);
    obj.insert(QStringLiteral("maxAutoPlayEpisodes"), m_maxAutoPlayEpisodes);
    obj.insert(QStringLiteral("seekStepSec"), m_seekStepSec);
    obj.insert(QStringLiteral("displayModePolicy"), m_displayModePolicy);
    obj.insert(QStringLiteral("modeSwitchDelayMs"), m_modeSwitchDelayMs);
    obj.insert(QStringLiteral("useDisplayResample"), m_useDisplayResample);
    obj.insert(QStringLiteral("introRegex"), m_introRegex);
    obj.insert(QStringLiteral("outroRegex"), m_outroRegex);
    obj.insert(QStringLiteral("uiScaleMultiplier"), m_uiScaleMultiplier);
    obj.insert(QStringLiteral("hideWatchedEpisodes"), m_hideWatchedEpisodes);
    obj.insert(QStringLiteral("losslessScalingMode"), m_losslessScalingMode);
    obj.insert(QStringLiteral("hdrToneMapping"), m_hdrToneMapping);
    obj.insert(QStringLiteral("touchGesturesEnabled"), m_touchGesturesEnabled);
    obj.insert(QStringLiteral("windowMode"), m_windowMode);
    obj.insert(QStringLiteral("frameGenMode"), m_frameGenMode);
    obj.insert(QStringLiteral("aiModelsDir"), m_aiModelsDir);
    obj.insert(QStringLiteral("aiFrameGenModel"), m_aiFrameGenModel);
    obj.insert(QStringLiteral("aiFrameGenMultiplier"), m_aiFrameGenMultiplier);
    obj.insert(QStringLiteral("aiUpscaleModel"), m_aiUpscaleModel);

    obj.insert(QStringLiteral("displayDefaultOutput"), m_displayDefaultOutput);
    obj.insert(QStringLiteral("displayFallbackMode"), m_displayFallbackMode);
    QJsonArray ignoredArr;
    for (const QString &p : m_displayIgnoredOutputs) {
        ignoredArr.append(p);
    }
    obj.insert(QStringLiteral("displayIgnoredOutputs"), ignoredArr);
    obj.insert(QStringLiteral("displaySplitStateFile"), m_displaySplitStateFile);
    QJsonObject dmObj;
    for (auto it = m_displayDesktopModes.begin(); it != m_displayDesktopModes.end(); ++it) {
        dmObj.insert(it.key(), it.value().toString());
    }
    obj.insert(QStringLiteral("displayDesktopModes"), dmObj);
    obj.insert(QStringLiteral("displayAvoidDci4k"), m_displayAvoidDci4k);
    obj.insert(QStringLiteral("displayMinHealthyHz"), m_displayMinHealthyHz);
    obj.insert(QStringLiteral("displayMaxDesktopHz"), m_displayMaxDesktopHz);
    obj.insert(QStringLiteral("displayCinema4kMinHeight"), m_displayCinema4kMinHeight);
    obj.insert(QStringLiteral("displayCinemaHdMode"), m_displayCinemaHdMode);
    obj.insert(QStringLiteral("displayCinemaUhdMode"), m_displayCinemaUhdMode);

    QFile file(m_configPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    return true;
}
