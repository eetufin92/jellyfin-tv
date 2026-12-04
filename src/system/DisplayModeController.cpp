#include "DisplayModeController.hpp"

#include "../core/AppConfig.hpp"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtEndian>

#include <cmath>
#include <cstring>

static constexpr const char kIpcMagic[] = "i3-ipc";
static constexpr quint32 kIpcRunCommand = 0;
static constexpr quint32 kIpcGetOutputs = 3;
static constexpr quint32 kIpcGetTree = 4;
static constexpr quint32 kIpcSubscribe = 2;

DisplayModeController::DisplayModeController(AppConfig *config, QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_desktopMode(baseDesktopMode())
    , m_currentMode(baseDesktopMode())
{
    m_evaluateDebounce.setSingleShot(true);
    m_evaluateDebounce.setInterval(120);
    connect(&m_evaluateDebounce, &QTimer::timeout, this, &DisplayModeController::queryOutputsAndEvaluate);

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
    if (!m_swaySockPath.isEmpty() && !m_desktopMode.isEmpty() && m_currentMode != m_desktopMode) {
        sendSwayCommand(QStringLiteral("output %1 mode %2").arg(m_outputName, m_desktopMode));
    }
}

QString DisplayModeController::baseDesktopMode()
{
    return QStringLiteral("2560x1440@119.998Hz");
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
                                                  const QString &desktopMode)
{
    const QString fallback = desktopMode.isEmpty() ? baseDesktopMode() : desktopMode;
    if (policy == QStringLiteral("off") || fps <= 0.0 || videoHeight <= 0) {
        return fallback;
    }

    const bool want4k = (videoHeight > 1440) || shaderActive;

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

    // If actual Sway output modes were probed, pick the best matching resolution + refresh
    if (!availableModes.isEmpty()) {
        const int preferredHeight = want4k ? 2160 : 1080;
        for (const OutputModeEntry &m : availableModes) {
            if (m.height == preferredHeight && std::abs(m.refreshHz - targetHz) < 0.012) {
                return m.modeString;
            }
        }
        // Fallback to any matching refresh (e.g. 1080p@50Hz when 4K lacks 50Hz)
        for (const OutputModeEntry &m : availableModes) {
            if (m.height >= 1080 && std::abs(m.refreshHz - targetHz) < 0.012) {
                return m.modeString;
            }
        }
        return fallback;
    }

    if (hzStr == QStringLiteral("50Hz")) {
        return QStringLiteral("1920x1080@50Hz");
    }
    return QStringLiteral("%1@%2").arg(want4k ? QStringLiteral("3840x2160") : QStringLiteral("1920x1080"), hzStr);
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
    if (m_swaySockPath.isEmpty()) {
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
    if (!m_swaySockPath.isEmpty()) {
        applyTargetMode(m_desktopMode);
    }
}

bool DisplayModeController::isSplitOrPipActive() const
{
    const QString runtimeDir = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (!runtimeDir.isEmpty() && QFileInfo::exists(runtimeDir + QStringLiteral("/sway_split_state"))) {
        return true;
    }
    return false;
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
        if (targetOut.isEmpty() && o.value(QStringLiteral("active")).toBool(false) && !name.startsWith(QStringLiteral("HEADLESS"))) {
            targetOut = o;
        }
    }

    if (!targetOut.isEmpty()) {
        m_outputName = targetOut.value(QStringLiteral("name")).toString();
        const QJsonObject cm = targetOut.value(QStringLiteral("current_mode")).toObject();
        if (!cm.isEmpty()) {
            m_currentMode = formatModeString(cm.value(QStringLiteral("width")).toInt(),
                                             cm.value(QStringLiteral("height")).toInt(),
                                             cm.value(QStringLiteral("refresh")).toInt());
            if (!m_playing && !m_outputName.startsWith(QStringLiteral("HEADLESS"))) {
                m_desktopMode = m_currentMode;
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
    }

    const bool onHeadless = m_outputName.startsWith(QStringLiteral("HEADLESS"));
    m_appWorkspaceActive = appVisible && !onHeadless;

    if (!m_appWorkspaceActive || !m_playing || isSplitOrPipActive()) {
        applyTargetMode(m_desktopMode);
        if (m_playing && m_videoHeight > 0 && m_fps > 0.0) {
            Q_EMIT modeReadyNoSwitch();
        }
        return;
    }

    const QString target = chooseModeForMedia(m_config ? m_config->displayModePolicy() : QStringLiteral("off"),
                                                m_fps,
                                                m_videoHeight,
                                                m_shaderActive,
                                                m_availableModes,
                                                m_desktopMode);
    if (target == m_currentMode) {
        Q_EMIT modeReadyNoSwitch();
        return;
    }
    applyTargetMode(target);
}

void DisplayModeController::applyTargetMode(const QString &targetMode)
{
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
