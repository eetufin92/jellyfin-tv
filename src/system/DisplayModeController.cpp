#include "DisplayModeController.hpp"

#include "../core/AppConfig.hpp"

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QWindow>
#include <QtEndian>

#include <cmath>
#include <cstring>

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

static constexpr const char kIpcMagic[] = "i3-ipc";
static constexpr quint32 kIpcRunCommand = 0;
static constexpr quint32 kIpcGetOutputs = 3;
static constexpr quint32 kIpcGetTree = 4;
static constexpr quint32 kIpcSubscribe = 2;

DisplayModeController::DisplayModeController(AppConfig *config, QObject *parent)
    : QObject(parent)
    , m_config(config)
{
    const DisplayModeRules rules = rulesFromConfig(m_config);
    m_outputName = rules.defaultOutput;
    m_desktopMode = rules.fallbackDesktopMode;
    m_currentMode = rules.fallbackDesktopMode;

    if (m_config) {
        connect(m_config, &AppConfig::configChanged, this, [this]() {
            if (!m_swaySockPath.isEmpty() || m_winAvailable) {
                m_evaluateDebounce.start(60);
            }
        });
    }

    m_evaluateDebounce.setSingleShot(true);
    m_evaluateDebounce.setInterval(120);
    connect(&m_evaluateDebounce, &QTimer::timeout, this, [this]() {
        if (m_winAvailable) {
            probeWindowsModesAndEvaluate();
        } else {
            queryOutputsAndEvaluate();
        }
    });

    connect(&m_eventSocket, &QLocalSocket::readyRead, this, [this]() {
        m_eventBuffer.append(m_eventSocket.readAll());
        while (m_eventBuffer.size() >= 14) {
            if (!m_eventBuffer.startsWith(kIpcMagic)) {
                m_eventBuffer.clear();
                break;
            }
            quint32 len = 0;
            std::memcpy(&len, m_eventBuffer.constData() + 6, sizeof(len));
            len = qFromLittleEndian(len);
            if (m_eventBuffer.size() < static_cast<int>(14 + len)) {
                break;
            }
            quint32 type = 0;
            std::memcpy(&type, m_eventBuffer.constData() + 10, sizeof(type));
            type = qFromLittleEndian(type);
            m_eventBuffer.remove(0, 14 + static_cast<int>(len));
            if ((type & 0x80000000U) != 0) {
                m_evaluateDebounce.start(120);
            }
        }
    });
}

DisplayModeController::~DisplayModeController()
{
#ifdef Q_OS_WIN
    if (m_winModeChanged && !m_winDeviceName.isEmpty()) {
        const auto wide = m_winDeviceName.toStdWString();
        ChangeDisplaySettingsExW(wide.c_str(), nullptr, nullptr, 0, nullptr);
    }
#endif
    if (!m_swaySockPath.isEmpty() && !m_desktopMode.isEmpty() && m_currentMode != m_desktopMode) {
        sendSwayCommand(QStringLiteral("output %1 mode %2").arg(m_outputName, m_desktopMode));
    }
}

QString DisplayModeController::baseDesktopMode()
{
    return QStringLiteral("2560x1440@119.998Hz");
}

DisplayModeRules DisplayModeController::rulesFromConfig(const AppConfig *config)
{
    DisplayModeRules rules;
    if (!config) {
        return rules;
    }
    if (!config->displayDefaultOutput().trimmed().isEmpty()) {
        rules.defaultOutput = config->displayDefaultOutput().trimmed();
    }
    if (!config->displayFallbackMode().trimmed().isEmpty()) {
        rules.fallbackDesktopMode = config->displayFallbackMode().trimmed();
    }
    rules.ignoredOutputPrefixes = config->displayIgnoredOutputs();
    rules.splitStateFile = config->displaySplitStateFile().trimmed();
    rules.avoidDci4k = config->displayAvoidDci4k();
    rules.minHealthyHz = config->displayMinHealthyHz();
    rules.maxDesktopHz = config->displayMaxDesktopHz();
    rules.cinema4kMinHeight = config->displayCinema4kMinHeight();
    if (!config->displayCinemaHdMode().trimmed().isEmpty()) {
        rules.cinemaHdMode = config->displayCinemaHdMode().trimmed();
    }
    if (!config->displayCinemaUhdMode().trimmed().isEmpty()) {
        rules.cinemaUhdMode = config->displayCinemaUhdMode().trimmed();
    }
    return rules;
}

bool DisplayModeController::isOutputIgnored(const QString &name, const QStringList &ignoredPrefixes)
{
    for (const QString &prefix : ignoredPrefixes) {
        if (!prefix.isEmpty() && name.startsWith(prefix, Qt::CaseInsensitive)) {
            return true;
        }
    }
    return false;
}

static void parseWxH(const QString &mode, int fallbackW, int fallbackH, int &outW, int &outH)
{
    static const QRegularExpression re(QStringLiteral(R"(^(\d+)x(\d+))"));
    const QRegularExpressionMatch m = re.match(mode);
    if (m.hasMatch()) {
        outW = m.captured(1).toInt();
        outH = m.captured(2).toInt();
        if (outW > 0 && outH > 0) return;
    }
    outW = fallbackW;
    outH = fallbackH;
}

QString DisplayModeController::pickHealthyDesktopMode(const QList<OutputModeEntry> &availableModes,
                                                      int curW,
                                                      int curH,
                                                      double curHz,
                                                      const QString &currentModeString,
                                                      const DisplayModeRules &rules)
{
    const bool isDci4k = rules.avoidDci4k && (curW == 4096 && curH == 2160);
    const double lowHzCutoff = std::max(0.0, static_cast<double>(rules.minHealthyHz) - 4.0);
    const bool isLowHz = (rules.minHealthyHz > 0 && curHz > 0.0 && curHz < lowHzCutoff);
    if (!isDci4k && !isLowHz) {
        return currentModeString;
    }

    auto isHealthy = [&](const OutputModeEntry &m) {
        const bool blockedDci = rules.avoidDci4k && (m.width == 4096 && m.height == 2160);
        return m.width > 0 && m.height >= 720
               && !blockedDci
               && m.refreshHz >= static_cast<double>(rules.minHealthyHz);
    };

    const int wantW = isDci4k ? 3840 : curW;
    const int wantH = curH;

    auto betterRefresh = [&](double a, double b) {
        const double cap = static_cast<double>(std::max(30, rules.maxDesktopHz));
        const bool aCap = (a <= cap);
        const bool bCap = (b <= cap);
        if (aCap != bCap) return aCap;
        return a > b;
    };

    const OutputModeEntry *bestSameRes = nullptr;
    for (const OutputModeEntry &m : availableModes) {
        if (!isHealthy(m)) continue;
        if (m.width == wantW && m.height == wantH) {
            if (!bestSameRes || betterRefresh(m.refreshHz, bestSameRes->refreshHz)) {
                bestSameRes = &m;
            }
        }
    }
    if (bestSameRes) {
        return bestSameRes->modeString;
    }

    const OutputModeEntry *bestAny = nullptr;
    for (const OutputModeEntry &m : availableModes) {
        if (!isHealthy(m)) continue;
        if (!bestAny) {
            bestAny = &m;
            continue;
        }
        const int64_t areaM = static_cast<int64_t>(m.width) * m.height;
        const int64_t areaBest = static_cast<int64_t>(bestAny->width) * bestAny->height;
        if (areaM != areaBest) {
            if (areaM > areaBest && (!rules.avoidDci4k || m.width <= 3840)) bestAny = &m;
        } else if (betterRefresh(m.refreshHz, bestAny->refreshHz)) {
            bestAny = &m;
        }
    }
    return bestAny ? bestAny->modeString : currentModeString;
}

static QString formatModeString(int w, int h, int refreshMillihz)
{
    const double hz = static_cast<double>(refreshMillihz) / 1000.0;
    return QStringLiteral("%1x%2@%3Hz").arg(w).arg(h).arg(QString::number(hz, 'g', 6));
}

QString DisplayModeController::chooseModeForMedia(const QString &policy,
                                                  double fps,
                                                  int videoHeight,
                                                  bool shaderActive,
                                                  const QList<OutputModeEntry> &availableModes,
                                                  const QString &desktopMode,
                                                  const DisplayModeRules &rules)
{
    const QString fallback = desktopMode.isEmpty()
                                 ? (rules.fallbackDesktopMode.isEmpty() ? baseDesktopMode() : rules.fallbackDesktopMode)
                                 : desktopMode;
    if (policy == QStringLiteral("off") || fps <= 0.0 || videoHeight <= 0) {
        return fallback;
    }

    const bool want4k = (videoHeight > rules.cinema4kMinHeight) || shaderActive;

    auto approx = [](double a, double b) {
        return std::abs(a - b) < 0.012;
    };

    double targetHz = 0.0;
    QString hzStr;
    if (approx(fps, 23.976)) {
        targetHz = 23.976;
        hzStr = QStringLiteral("23.976Hz");
    } else if (approx(fps, 24.0)) {
        targetHz = 24.0;
        hzStr = QStringLiteral("24Hz");
    } else if (approx(fps, 25.0)) {
        targetHz = 25.0;
        hzStr = QStringLiteral("25Hz");
    } else if (approx(fps, 50.0)) {
        targetHz = 50.0;
        hzStr = QStringLiteral("50Hz");
    } else if (approx(fps, 29.97) || approx(fps, 59.94)) {
        targetHz = 59.94;
        hzStr = QStringLiteral("59.94Hz");
    } else if (approx(fps, 30.0) || approx(fps, 60.0)) {
        targetHz = 60.0;
        hzStr = QStringLiteral("60Hz");
    } else {
        return fallback;
    }

    int preferredWidth = 0;
    int preferredHeight = 0;
    parseWxH(want4k ? rules.cinemaUhdMode : rules.cinemaHdMode,
             want4k ? 3840 : 1920,
             want4k ? 2160 : 1080,
             preferredWidth,
             preferredHeight);

    // If actual output modes were probed, pick matching resolution + refresh
    if (!availableModes.isEmpty()) {
        if (policy == QStringLiteral("refresh")) {
            static const QRegularExpression resRe(QStringLiteral(R"(^(\d+)x(\d+)@)"));
            const QRegularExpressionMatch mRes = resRe.match(fallback);
            const int deskW = mRes.hasMatch() ? mRes.captured(1).toInt() : 0;
            const int deskH = mRes.hasMatch() ? mRes.captured(2).toInt() : 0;
            if (deskW > 0 && deskH > 0) {
                for (const OutputModeEntry &m : availableModes) {
                    if (m.width == deskW && m.height == deskH && std::abs(m.refreshHz - targetHz) < 0.012) {
                        return m.modeString;
                    }
                }
            }
            return fallback;
        }

        for (const OutputModeEntry &m : availableModes) {
            if (m.width == preferredWidth && m.height == preferredHeight && std::abs(m.refreshHz - targetHz) < 0.012) {
                return m.modeString;
            }
        }
        for (const OutputModeEntry &m : availableModes) {
            const bool blockedDci = rules.avoidDci4k && (m.width == 4096 && m.height == 2160);
            if (m.height == preferredHeight && !blockedDci && std::abs(m.refreshHz - targetHz) < 0.012) {
                return m.modeString;
            }
        }
        // Fallback to any matching non-DCI refresh (e.g. 1080p@50Hz when 4K lacks 50Hz)
        for (const OutputModeEntry &m : availableModes) {
            const bool blockedDci = rules.avoidDci4k && (m.width == 4096 && m.height == 2160);
            if (m.height >= 1080 && !blockedDci && std::abs(m.refreshHz - targetHz) < 0.012) {
                return m.modeString;
            }
        }
        return fallback;
    }

    if (policy == QStringLiteral("refresh")) {
        return fallback;
    }

    if (hzStr == QStringLiteral("50Hz")) {
        return QStringLiteral("%1@50Hz").arg(rules.cinemaHdMode);
    }
    return QStringLiteral("%1@%2").arg(want4k ? rules.cinemaUhdMode : rules.cinemaHdMode, hzStr);
}

QByteArray DisplayModeController::packIpc(quint32 type, const QByteArray &payload)
{
    QByteArray out;
    out.reserve(14 + payload.size());
    out.append(kIpcMagic, 6);
    quint32 leLen = qToLittleEndian(static_cast<quint32>(payload.size()));
    quint32 leType = qToLittleEndian(type);
    out.append(reinterpret_cast<const char *>(&leLen), 4);
    out.append(reinterpret_cast<const char *>(&leType), 4);
    out.append(payload);
    return out;
}

void DisplayModeController::start()
{
    m_swaySockPath = qEnvironmentVariable("SWAYSOCK");
    if (m_swaySockPath.isEmpty()) {
        const QString runtimeDir = qEnvironmentVariable("XDG_RUNTIME_DIR");
        if (!runtimeDir.isEmpty()) {
            const QDir dir(runtimeDir);
            const QStringList socks = dir.entryList({QStringLiteral("sway-ipc*.sock")}, QDir::System | QDir::Files);
            if (!socks.isEmpty()) {
                m_swaySockPath = runtimeDir + QLatin1Char('/') + socks.first();
            }
        }
    }
#ifdef Q_OS_WIN
    if (m_swaySockPath.isEmpty()) {
        probeWindowsModesAndEvaluate();
    }
#endif
    Q_EMIT availableChanged();
    if (!m_swaySockPath.isEmpty()) {
        subscribeSwayEvents();
        queryOutputsAndEvaluate();
    }
}

void DisplayModeController::subscribeSwayEvents()
{
    if (m_swaySockPath.isEmpty()) return;
    if (m_eventSocket.state() == QLocalSocket::ConnectedState) return;

    m_eventSocket.connectToServer(m_swaySockPath);
    if (m_eventSocket.waitForConnected(300)) {
        m_eventSocket.write(packIpc(kIpcSubscribe, QByteArrayLiteral(R"(["workspace","window"])")));
        m_eventSocket.flush();
    }
}

void DisplayModeController::updatePlaybackState(bool playing, int videoHeight, double fps, const QString &shaderProfile)
{
    m_playing = playing;
    m_videoHeight = videoHeight;
    m_fps = fps;
    m_shaderActive = (shaderProfile != QStringLiteral("off"));
    if (!isAvailable()) {
        if (m_playing && m_videoHeight > 0 && m_fps > 0.0) {
            Q_EMIT modeReadyNoSwitch();
        }
        return;
    }
    if (m_playing && m_videoHeight > 0 && m_fps > 0.0) {
        m_evaluateDebounce.start(20);
    } else {
        m_evaluateDebounce.start(120);
    }
}

void DisplayModeController::restoreDesktopMode()
{
    m_playing = false;
    m_videoHeight = 0;
    m_fps = 0.0;
    if (!m_targetMode.isEmpty()) {
        m_targetMode.clear();
        Q_EMIT targetModeChanged();
    }
    if (isAvailable()) {
        applyTargetMode(m_desktopMode);
    }
}

void DisplayModeController::captureCurrentDesktopMode()
{
    if (m_currentMode.isEmpty() || m_outputName.isEmpty()) return;
    if (m_desktopMode != m_currentMode) {
        m_desktopMode = m_currentMode;
        Q_EMIT desktopModeChanged();
    }
    m_desktopModeLocked = true;
    if (m_config) {
        m_config->setDisplayDesktopModeForOutput(m_outputName, m_currentMode);
    }
}

bool DisplayModeController::isSplitOrPipActive() const
{
    const DisplayModeRules rules = rulesFromConfig(m_config);
    if (rules.splitStateFile.isEmpty()) {
        return false;
    }
    if (rules.splitStateFile.startsWith(QLatin1Char('/'))) {
        return QFileInfo::exists(rules.splitStateFile);
    }
    const QString runtimeDir = qEnvironmentVariable("XDG_RUNTIME_DIR");
    return !runtimeDir.isEmpty() && QFileInfo::exists(runtimeDir + QLatin1Char('/') + rules.splitStateFile);
}

static bool findAppVisibleInTree(const QJsonObject &node, bool &isVisibleOutput, QString &outOutputName)
{
    const QString appId = node.value(QStringLiteral("app_id")).toString();
    if (appId == QStringLiteral("jellyfin-tv")) {
        isVisibleOutput = node.value(QStringLiteral("visible")).toBool(true);
        return true;
    }
    const QJsonArray nodes = node.value(QStringLiteral("nodes")).toArray();
    for (const QJsonValue &v : nodes) {
        if (findAppVisibleInTree(v.toObject(), isVisibleOutput, outOutputName)) {
            if (node.value(QStringLiteral("type")).toString() == QStringLiteral("output")) {
                outOutputName = node.value(QStringLiteral("name")).toString();
            }
            return true;
        }
    }
    const QJsonArray floats = node.value(QStringLiteral("floating_nodes")).toArray();
    for (const QJsonValue &v : floats) {
        if (findAppVisibleInTree(v.toObject(), isVisibleOutput, outOutputName)) {
            if (node.value(QStringLiteral("type")).toString() == QStringLiteral("output")) {
                outOutputName = node.value(QStringLiteral("name")).toString();
            }
            return true;
        }
    }
    return false;
}

static QByteArray sendIpcQuery(const QString &sockPath, quint32 type)
{
    QLocalSocket sock;
    sock.connectToServer(sockPath);
    if (!sock.waitForConnected(250)) {
        return {};
    }
    // Same pack format
    QByteArray req;
    req.append(kIpcMagic, 6);
    quint32 leLen = qToLittleEndian(quint32(0));
    quint32 leType = qToLittleEndian(type);
    req.append(reinterpret_cast<const char *>(&leLen), 4);
    req.append(reinterpret_cast<const char *>(&leType), 4);
    sock.write(req);
    sock.flush();
    if (!sock.waitForReadyRead(300)) {
        return {};
    }
    QByteArray resp = sock.readAll();
    while (resp.size() < 14 && sock.waitForReadyRead(100)) {
        resp.append(sock.readAll());
    }
    if (resp.size() < 14 || !resp.startsWith(kIpcMagic)) {
        return {};
    }
    quint32 len = 0;
    std::memcpy(&len, resp.constData() + 6, sizeof(len));
    len = qFromLittleEndian(len);
    while (resp.size() < static_cast<int>(14 + len) && sock.waitForReadyRead(100)) {
        resp.append(sock.readAll());
    }
    return resp.mid(14, static_cast<int>(len));
}

void DisplayModeController::queryOutputsAndEvaluate()
{
    if (m_swaySockPath.isEmpty()) {
        return;
    }

    const DisplayModeRules rules = rulesFromConfig(m_config);

    // Locate which output jellyfin-tv is currently on and whether it is visible
    bool appVisible = false;
    QString detectedOutput;
    const QByteArray treeRaw = sendIpcQuery(m_swaySockPath, kIpcGetTree);
    if (!treeRaw.isEmpty()) {
        findAppVisibleInTree(QJsonDocument::fromJson(treeRaw).object(), appVisible, detectedOutput);
    }

    const QByteArray outRaw = sendIpcQuery(m_swaySockPath, kIpcGetOutputs);
    if (outRaw.isEmpty()) {
        return;
    }
    const QJsonArray outputs = QJsonDocument::fromJson(outRaw).array();

    QJsonObject targetOut;
    for (const QJsonValue &ov : outputs) {
        const QJsonObject o = ov.toObject();
        const QString name = o.value(QStringLiteral("name")).toString();
        if (!detectedOutput.isEmpty() && name == detectedOutput) {
            targetOut = o;
            break;
        }
        if (targetOut.isEmpty() && o.value(QStringLiteral("active")).toBool(false) && !isOutputIgnored(name, rules.ignoredOutputPrefixes)) {
            targetOut = o;
        }
    }

    if (!targetOut.isEmpty()) {
        const QString newOutName = targetOut.value(QStringLiteral("name")).toString();
        if (m_outputName != newOutName) {
            m_outputName = newOutName;
            m_desktopModeLocked = false;
            Q_EMIT outputNameChanged();
        }
        const QJsonObject cm = targetOut.value(QStringLiteral("current_mode")).toObject();
        const int cmW = cm.value(QStringLiteral("width")).toInt();
        const int cmH = cm.value(QStringLiteral("height")).toInt();
        const double cmHz = cm.value(QStringLiteral("refresh")).toDouble() / 1000.0;
        if (!cm.isEmpty()) {
            const QString curStr = formatModeString(cmW, cmH, cm.value(QStringLiteral("refresh")).toInt());
            if (m_currentMode != curStr) {
                m_currentMode = curStr;
                Q_EMIT currentModeChanged();
            }
        }
        m_availableModes.clear();
        const QJsonArray modes = targetOut.value(QStringLiteral("modes")).toArray();
        for (const QJsonValue &mv : modes) {
            const QJsonObject mo = mv.toObject();
            OutputModeEntry e;
            e.width = mo.value(QStringLiteral("width")).toInt();
            e.height = mo.value(QStringLiteral("height")).toInt();
            e.refreshHz = mo.value(QStringLiteral("refresh")).toDouble() / 1000.0;
            e.modeString = formatModeString(e.width, e.height, mo.value(QStringLiteral("refresh")).toInt());
            m_availableModes.append(e);
        }
        const bool ignoredOut = isOutputIgnored(m_outputName, rules.ignoredOutputPrefixes);
        if (!m_playing && !ignoredOut && !cm.isEmpty()) {
            const bool isDci = rules.avoidDci4k && (cmW == 4096 && cmH == 2160);
            const double lowCutoff = std::max(0.0, static_cast<double>(rules.minHealthyHz) - 4.0);
            const bool isLowHz = (rules.minHealthyHz > 0 && cmHz > 0.0 && cmHz < lowCutoff);
            if (!isDci && !isLowHz) {
                if (m_desktopMode != m_currentMode) {
                    m_desktopMode = m_currentMode;
                    Q_EMIT desktopModeChanged();
                }
                m_desktopModeLocked = true;
                if (m_config) {
                    m_config->setDisplayDesktopModeForOutput(m_outputName, m_desktopMode);
                }
            } else if (!m_desktopModeLocked) {
                QString recovered;
                if (m_config) {
                    const QString saved = m_config->displayDesktopModeForOutput(m_outputName);
                    if (!saved.isEmpty()) {
                        for (const OutputModeEntry &entry : m_availableModes) {
                            if (entry.modeString == saved) {
                                recovered = saved;
                                break;
                            }
                        }
                    }
                }
                if (recovered.isEmpty()) {
                    recovered = pickHealthyDesktopMode(m_availableModes, cmW, cmH, cmHz, m_currentMode, rules);
                }
                if (m_desktopMode != recovered) {
                    m_desktopMode = recovered;
                    Q_EMIT desktopModeChanged();
                }
                m_desktopModeLocked = true;
            }
        }
    }

    const bool onIgnored = isOutputIgnored(m_outputName, rules.ignoredOutputPrefixes);
    m_appWorkspaceActive = appVisible && !onIgnored;

    if (!m_appWorkspaceActive || !m_playing || isSplitOrPipActive()) {
        applyTargetMode(m_desktopMode);
        if (m_playing && m_videoHeight > 0 && m_fps > 0.0) {
            Q_EMIT modeReadyNoSwitch();
        }
        return;
    }

    const QString effectivePolicy = (m_config && !m_config->aiFrameGenModel().isEmpty())
                                      ? QStringLiteral("off")
                                      : (m_config ? m_config->displayModePolicy() : QStringLiteral("off"));
    const QString target = chooseModeForMedia(effectivePolicy,
                                                m_fps,
                                                m_videoHeight,
                                                m_shaderActive,
                                                m_availableModes,
                                                m_desktopMode,
                                                rules);
    if (target == m_currentMode) {
        Q_EMIT modeReadyNoSwitch();
        return;
    }
    applyTargetMode(target);
}

void DisplayModeController::probeWindowsModesAndEvaluate()
{
#ifdef Q_OS_WIN
    HWND hwnd = nullptr;
    if (QWindow *fw = QGuiApplication::focusWindow()) {
        hwnd = reinterpret_cast<HWND>(fw->winId());
    } else if (!QGuiApplication::topLevelWindows().isEmpty()) {
        hwnd = reinterpret_cast<HWND>(QGuiApplication::topLevelWindows().constFirst()->winId());
    }
    HMONITOR hMon = hwnd ? MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST)
                         : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (!hMon || !GetMonitorInfoW(hMon, &mi)) {
        return;
    }

    const QString devName = QString::fromWCharArray(mi.szDevice);
    if (m_winModeChanged && !m_winDeviceName.isEmpty() && devName != m_winDeviceName) {
        const auto oldWide = m_winDeviceName.toStdWString();
        ChangeDisplaySettingsExW(oldWide.c_str(), nullptr, nullptr, 0, nullptr);
        m_winModeChanged = false;
    }
    m_winDeviceName = devName;

    auto winFreqToDouble = [](DWORD freq) -> double {
        if (freq == 23) return 23.976;
        if (freq == 59) return 59.94;
        if (freq == 119) return 119.88;
        return static_cast<double>(freq);
    };
    auto formatWinMode = [&](DWORD w, DWORD h, DWORD freq) -> QString {
        if (freq == 23) return QStringLiteral("%1x%2@23.976Hz").arg(w).arg(h);
        if (freq == 59) return QStringLiteral("%1x%2@59.94Hz").arg(w).arg(h);
        if (freq == 119) return QStringLiteral("%1x%2@119.88Hz").arg(w).arg(h);
        return QStringLiteral("%1x%2@%3Hz").arg(w).arg(h).arg(freq);
    };

    const auto wideDev = m_winDeviceName.toStdWString();
    DEVMODEW curDm{};
    curDm.dmSize = sizeof(curDm);
    if (EnumDisplaySettingsW(wideDev.c_str(), ENUM_CURRENT_SETTINGS, &curDm)) {
        const QString curStr = formatWinMode(curDm.dmPelsWidth, curDm.dmPelsHeight, curDm.dmDisplayFrequency);
        m_currentMode = curStr;
        if (!m_playing && !m_winModeChanged) {
            m_desktopMode = curStr;
        }
    }

    m_availableModes.clear();
    m_winModes.clear();
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    for (DWORD i = 0; EnumDisplaySettingsW(wideDev.c_str(), i, &dm); ++i) {
        if (dm.dmBitsPerPel != 32 || dm.dmDisplayOrientation != DMDO_DEFAULT) {
            dm.dmSize = sizeof(dm);
            continue;
        }
        if (dm.dmPelsWidth < 1280 || dm.dmPelsHeight < 720 || dm.dmDisplayFrequency < 23) {
            dm.dmSize = sizeof(dm);
            continue;
        }
        const QString modeStr = formatWinMode(dm.dmPelsWidth, dm.dmPelsHeight, dm.dmDisplayFrequency);
        if (!m_winModes.contains(modeStr) || dm.dmDisplayFixedOutput == DMDFO_DEFAULT) {
            if (!m_winModes.contains(modeStr)) {
                OutputModeEntry entry;
                entry.width = static_cast<int>(dm.dmPelsWidth);
                entry.height = static_cast<int>(dm.dmPelsHeight);
                entry.refreshHz = winFreqToDouble(dm.dmDisplayFrequency);
                entry.modeString = modeStr;
                m_availableModes.append(entry);
            }
            m_winModes.insert(modeStr, QByteArray(reinterpret_cast<const char *>(&dm), sizeof(dm)));
        }
        dm = DEVMODEW{};
        dm.dmSize = sizeof(dm);
    }

    if (!m_winAvailable && !m_availableModes.isEmpty()) {
        m_winAvailable = true;
        Q_EMIT availableChanged();
    }

    if (!m_playing || m_videoHeight <= 0 || m_fps <= 0.0) {
        applyTargetMode(m_desktopMode);
        return;
    }

    const DisplayModeRules rules = rulesFromConfig(m_config);
    const QString effectivePolicy = (m_config && !m_config->aiFrameGenModel().isEmpty())
                                      ? QStringLiteral("off")
                                      : (m_config ? m_config->displayModePolicy() : QStringLiteral("off"));
    const QString target = chooseModeForMedia(effectivePolicy,
                                                m_fps,
                                                m_videoHeight,
                                                m_shaderActive,
                                                m_availableModes,
                                                m_desktopMode,
                                                rules);
    if (target == m_currentMode) {
        Q_EMIT modeReadyNoSwitch();
        return;
    }
    applyTargetMode(target);
#endif
}

void DisplayModeController::applyTargetMode(const QString &targetMode)
{
#ifdef Q_OS_WIN
    if (m_winAvailable && m_swaySockPath.isEmpty()) {
        if (targetMode.isEmpty() || targetMode == m_currentMode || m_winDeviceName.isEmpty()) {
            return;
        }
        const auto wideDev = m_winDeviceName.toStdWString();
        if (targetMode == m_desktopMode) {
            if (m_winModeChanged) {
                ChangeDisplaySettingsExW(wideDev.c_str(), nullptr, nullptr, 0, nullptr);
                m_winModeChanged = false;
            }
            if (!m_targetMode.isEmpty()) {
                m_targetMode.clear();
                Q_EMIT targetModeChanged();
            }
            m_currentMode = m_desktopMode;
            Q_EMIT currentModeChanged();
            return;
        }
        const QByteArray raw = m_winModes.value(targetMode);
        if (raw.size() == sizeof(DEVMODEW)) {
            DEVMODEW dm{};
            std::memcpy(&dm, raw.constData(), sizeof(dm));
            if (ChangeDisplaySettingsExW(wideDev.c_str(), &dm, nullptr, CDS_FULLSCREEN, nullptr) == DISP_CHANGE_SUCCESSFUL) {
                m_winModeChanged = true;
                if (m_targetMode != targetMode) {
                    m_targetMode = targetMode;
                    Q_EMIT targetModeChanged();
                }
                m_currentMode = targetMode;
                Q_EMIT currentModeChanged();
                if (m_playing && m_config && m_config->modeSwitchDelayMs() > 0) {
                    Q_EMIT modeSwitched(targetMode, m_config->modeSwitchDelayMs());
                }
            } else if (m_playing) {
                Q_EMIT modeReadyNoSwitch();
            }
        }
        return;
    }
#endif
    if (targetMode.isEmpty() || targetMode == m_currentMode || m_outputName.isEmpty()) {
        return;
    }
    if (m_targetMode != targetMode) {
        m_targetMode = (targetMode == m_desktopMode) ? QString() : targetMode;
        Q_EMIT targetModeChanged();
    }
    sendSwayCommand(QStringLiteral("output %1 mode %2").arg(m_outputName, targetMode));
    m_currentMode = targetMode;
    Q_EMIT currentModeChanged();
    if (m_playing && m_config && m_config->modeSwitchDelayMs() > 0 && targetMode != m_desktopMode) {
        Q_EMIT modeSwitched(targetMode, m_config->modeSwitchDelayMs());
    }
}

void DisplayModeController::sendSwayCommand(const QString &cmd)
{
    if (m_swaySockPath.isEmpty()) return;
    QLocalSocket sock;
    sock.connectToServer(m_swaySockPath);
    if (!sock.waitForConnected(250)) {
        return;
    }
    sock.write(packIpc(kIpcRunCommand, cmd.toUtf8()));
    sock.flush();
    sock.waitForReadyRead(200);
}
