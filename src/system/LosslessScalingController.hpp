#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVector>

class AppConfig;

/// Optional Windows integration for Lossless Scaling (LS / LSFG).
/// Detects Steam / standalone Lossless Scaling installs, reads configured
/// hotkeys from Settings.xml, keeps the Qt OpenGL window borderless-capturable
/// when enabled, and optionally auto-toggles scaling during video playback.
class LosslessScalingController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool installed READ isInstalled NOTIFY stateChanged)
    Q_PROPERTY(bool running READ isRunning NOTIFY stateChanged)
    Q_PROPERTY(bool active READ isActive NOTIFY stateChanged)
    Q_PROPERTY(bool useBorderlessWindow READ useBorderlessWindow NOTIFY stateChanged)
    Q_PROPERTY(QString hotkeyText READ hotkeyText NOTIFY stateChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)

public:
    explicit LosslessScalingController(AppConfig *config, QObject *parent = nullptr);
    ~LosslessScalingController() override;

    bool isInstalled() const { return m_installed; }
    bool isRunning() const { return m_running; }
    bool isActive() const { return m_active; }
    bool useBorderlessWindow() const;
    QString hotkeyText() const { return m_hotkeyText; }
    QString statusText() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setPlaybackActive(bool playing);

Q_SIGNALS:
    void stateChanged();

private:
    void parseHotkeySettings(const QString &settingsXmlPath);
    bool isProcessRunning() const;
    bool ensureLaunched();
    bool triggerHotkey();
    void applyToggle(bool desiredActive);

    AppConfig *m_config = nullptr;
    bool m_installed = false;
    bool m_running = false;
    bool m_active = false;
    bool m_desiredActive = false;
    QString m_exePath;
    QString m_hotkeyText = QStringLiteral("Ctrl+Alt+S");
    QVector<unsigned short> m_modifierVks;
    unsigned short m_keyVk = 0x53; // 'S'
    QTimer m_toggleTimer;
};
