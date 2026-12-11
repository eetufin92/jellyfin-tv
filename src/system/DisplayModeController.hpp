#pragma once

#include <QByteArray>
#include <QHash>
#include <QLocalSocket>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

class AppConfig;

struct OutputModeEntry {
    int width = 0;
    int height = 0;
    double refreshHz = 0.0;
    QString modeString;
};

class DisplayModeController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ isAvailable NOTIFY availableChanged)
    Q_PROPERTY(QString currentMode READ currentMode NOTIFY currentModeChanged)
    Q_PROPERTY(QString targetMode READ targetMode NOTIFY targetModeChanged)

public:
    explicit DisplayModeController(AppConfig *config, QObject *parent = nullptr);
    ~DisplayModeController() override;

    bool isAvailable() const { return !m_swaySockPath.isEmpty() || m_winAvailable; }
    QString currentMode() const { return m_currentMode; }
    QString targetMode() const { return m_targetMode; }
    QString desktopMode() const { return m_desktopMode; }

    Q_INVOKABLE void start();
    Q_INVOKABLE void updatePlaybackState(bool playing, int videoHeight, double fps, const QString &shaderProfile);
    Q_INVOKABLE void restoreDesktopMode();

    static QString baseDesktopMode();
    static QString pickHealthyDesktopMode(const QList<OutputModeEntry> &availableModes,
                                          int curW,
                                          int curH,
                                          double curHz,
                                          const QString &currentModeString);
    static QString chooseModeForMedia(const QString &policy,
                                      double fps,
                                      int videoHeight,
                                      bool shaderActive,
                                      const QList<OutputModeEntry> &availableModes = {},
                                      const QString &desktopMode = QString());

Q_SIGNALS:
    void availableChanged();
    void currentModeChanged();
    void targetModeChanged();
    void modeSwitched(const QString &newMode, int delayMs);
    void modeReadyNoSwitch();

private:
    void subscribeSwayEvents();
    void queryOutputsAndEvaluate();
    void probeWindowsModesAndEvaluate();
    void sendSwayCommand(const QString &cmd);
    bool isSplitOrPipActive() const;
    void applyTargetMode(const QString &targetMode);

    static QByteArray packIpc(quint32 type, const QByteArray &payload = QByteArray());

    AppConfig *m_config;
    QLocalSocket m_eventSocket;
    QByteArray m_eventBuffer;
    QTimer m_evaluateDebounce;

    QString m_swaySockPath;
    bool m_winAvailable = false;
    bool m_winModeChanged = false;
    QString m_winDeviceName;
    QHash<QString, QByteArray> m_winModes;
    QString m_outputName = QStringLiteral("DP-1");
    QString m_desktopMode;
    QString m_currentMode;
    QString m_targetMode;
    QList<OutputModeEntry> m_availableModes;
    bool m_playing = false;
    bool m_desktopModeLocked = false;
    int m_videoHeight = 0;
    double m_fps = 0.0;
    bool m_shaderActive = false;
    bool m_appWorkspaceActive = true;
};
