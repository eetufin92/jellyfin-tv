#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

class AppConfig : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString serverUrl READ serverUrl WRITE setServerUrl NOTIFY configChanged)
    Q_PROPERTY(QString accessToken READ accessToken NOTIFY configChanged)
    Q_PROPERTY(QString userId READ userId NOTIFY configChanged)
    Q_PROPERTY(QString username READ username NOTIFY configChanged)
    Q_PROPERTY(QString deviceId READ deviceId CONSTANT)
    Q_PROPERTY(bool isAuthenticated READ isAuthenticated NOTIFY configChanged)

    Q_PROPERTY(bool autoSkipIntro READ autoSkipIntro WRITE setAutoSkipIntro NOTIFY configChanged)
    Q_PROPERTY(bool autoPlayNext READ autoPlayNext WRITE setAutoPlayNext NOTIFY configChanged)
    Q_PROPERTY(int nextUpCountdownSec READ nextUpCountdownSec WRITE setNextUpCountdownSec NOTIFY configChanged)
    Q_PROPERTY(int maxAutoPlayEpisodes READ maxAutoPlayEpisodes WRITE setMaxAutoPlayEpisodes NOTIFY configChanged)
    Q_PROPERTY(int seekStepSec READ seekStepSec WRITE setSeekStepSec NOTIFY configChanged)
    Q_PROPERTY(QString displayModePolicy READ displayModePolicy WRITE setDisplayModePolicy NOTIFY configChanged)
    Q_PROPERTY(int modeSwitchDelayMs READ modeSwitchDelayMs WRITE setModeSwitchDelayMs NOTIFY configChanged)
    Q_PROPERTY(bool useDisplayResample READ useDisplayResample WRITE setUseDisplayResample NOTIFY configChanged)
    Q_PROPERTY(QString introRegex READ introRegex WRITE setIntroRegex NOTIFY configChanged)
    Q_PROPERTY(QString outroRegex READ outroRegex WRITE setOutroRegex NOTIFY configChanged)
    Q_PROPERTY(double uiScaleMultiplier READ uiScaleMultiplier WRITE setUiScaleMultiplier NOTIFY configChanged)
    Q_PROPERTY(bool hideWatchedEpisodes READ hideWatchedEpisodes WRITE setHideWatchedEpisodes NOTIFY configChanged)
    Q_PROPERTY(QString losslessScalingMode READ losslessScalingMode WRITE setLosslessScalingMode NOTIFY configChanged)
    Q_PROPERTY(QString hdrToneMapping READ hdrToneMapping WRITE setHdrToneMapping NOTIFY configChanged)
    Q_PROPERTY(bool touchGesturesEnabled READ touchGesturesEnabled WRITE setTouchGesturesEnabled NOTIFY configChanged)
    Q_PROPERTY(QString windowMode READ windowMode WRITE setWindowMode NOTIFY configChanged)
    Q_PROPERTY(QString frameGenMode READ frameGenMode WRITE setFrameGenMode NOTIFY configChanged)
    Q_PROPERTY(QString aiModelsDir READ aiModelsDir WRITE setAiModelsDir NOTIFY configChanged)
    Q_PROPERTY(QString aiFrameGenModel READ aiFrameGenModel WRITE setAiFrameGenModel NOTIFY configChanged)
    Q_PROPERTY(int aiFrameGenMultiplier READ aiFrameGenMultiplier WRITE setAiFrameGenMultiplier NOTIFY configChanged)
    Q_PROPERTY(QString aiUpscaleModel READ aiUpscaleModel WRITE setAiUpscaleModel NOTIFY configChanged)

    Q_PROPERTY(QString displayDefaultOutput READ displayDefaultOutput WRITE setDisplayDefaultOutput NOTIFY configChanged)
    Q_PROPERTY(QString displayFallbackMode READ displayFallbackMode WRITE setDisplayFallbackMode NOTIFY configChanged)
    Q_PROPERTY(QStringList displayIgnoredOutputs READ displayIgnoredOutputs WRITE setDisplayIgnoredOutputs NOTIFY configChanged)
    Q_PROPERTY(QString displayIgnoredOutputsText READ displayIgnoredOutputsText WRITE setDisplayIgnoredOutputsText NOTIFY configChanged)
    Q_PROPERTY(QString displaySplitStateFile READ displaySplitStateFile WRITE setDisplaySplitStateFile NOTIFY configChanged)
    Q_PROPERTY(QVariantMap displayDesktopModes READ displayDesktopModes NOTIFY configChanged)
    Q_PROPERTY(bool displayAvoidDci4k READ displayAvoidDci4k WRITE setDisplayAvoidDci4k NOTIFY configChanged)
    Q_PROPERTY(int displayMinHealthyHz READ displayMinHealthyHz WRITE setDisplayMinHealthyHz NOTIFY configChanged)
    Q_PROPERTY(int displayMaxDesktopHz READ displayMaxDesktopHz WRITE setDisplayMaxDesktopHz NOTIFY configChanged)
    Q_PROPERTY(int displayCinema4kMinHeight READ displayCinema4kMinHeight WRITE setDisplayCinema4kMinHeight NOTIFY configChanged)
    Q_PROPERTY(QString displayCinemaHdMode READ displayCinemaHdMode WRITE setDisplayCinemaHdMode NOTIFY configChanged)
    Q_PROPERTY(QString displayCinemaUhdMode READ displayCinemaUhdMode WRITE setDisplayCinemaUhdMode NOTIFY configChanged)

public:
    explicit AppConfig(const QString &configPath = QString(), QObject *parent = nullptr);

    QString configFilePath() const;

    QString serverUrl() const { return m_serverUrl; }
    void setServerUrl(const QString &url);

    QString accessToken() const { return m_accessToken; }
    QString userId() const { return m_userId; }
    QString username() const { return m_username; }
    QString deviceId() const { return m_deviceId; }
    bool isAuthenticated() const { return !m_serverUrl.isEmpty() && !m_accessToken.isEmpty() && !m_userId.isEmpty(); }

    void setSession(const QString &serverUrl, const QString &accessToken, const QString &userId, const QString &username);
    Q_INVOKABLE void clearSession();

    bool autoSkipIntro() const { return m_autoSkipIntro; }
    void setAutoSkipIntro(bool enabled);

    bool autoPlayNext() const { return m_autoPlayNext; }
    void setAutoPlayNext(bool enabled);

    int nextUpCountdownSec() const { return m_nextUpCountdownSec; }
    void setNextUpCountdownSec(int seconds);

    int maxAutoPlayEpisodes() const { return m_maxAutoPlayEpisodes; }
    void setMaxAutoPlayEpisodes(int count);

    int seekStepSec() const { return m_seekStepSec; }
    void setSeekStepSec(int seconds);

    QString displayModePolicy() const { return m_displayModePolicy; }
    void setDisplayModePolicy(const QString &policy);

    int modeSwitchDelayMs() const { return m_modeSwitchDelayMs; }
    void setModeSwitchDelayMs(int delayMs);

    bool useDisplayResample() const { return m_useDisplayResample; }
    void setUseDisplayResample(bool enabled);

    QString introRegex() const { return m_introRegex; }
    void setIntroRegex(const QString &pattern);

    QString outroRegex() const { return m_outroRegex; }
    void setOutroRegex(const QString &pattern);

    double uiScaleMultiplier() const { return m_uiScaleMultiplier; }
    void setUiScaleMultiplier(double scale);

    bool hideWatchedEpisodes() const { return m_hideWatchedEpisodes; }
    void setHideWatchedEpisodes(bool hide);

    QString losslessScalingMode() const { return m_losslessScalingMode; }
    void setLosslessScalingMode(const QString &mode);

    QString hdrToneMapping() const { return m_hdrToneMapping; }
    void setHdrToneMapping(const QString &mode);

    bool touchGesturesEnabled() const { return m_touchGesturesEnabled; }
    void setTouchGesturesEnabled(bool enabled);

    QString windowMode() const { return m_windowMode; }
    void setWindowMode(const QString &mode);

    QString frameGenMode() const { return m_frameGenMode; }
    void setFrameGenMode(const QString &mode);

    QString aiModelsDir() const { return m_aiModelsDir; }
    void setAiModelsDir(const QString &dir);

    QString aiFrameGenModel() const { return m_aiFrameGenModel; }
    void setAiFrameGenModel(const QString &model);

    int aiFrameGenMultiplier() const { return m_aiFrameGenMultiplier; }
    void setAiFrameGenMultiplier(int multiplier);

    QString aiUpscaleModel() const { return m_aiUpscaleModel; }
    void setAiUpscaleModel(const QString &model);

    QString displayDefaultOutput() const { return m_displayDefaultOutput; }
    void setDisplayDefaultOutput(const QString &output);

    QString displayFallbackMode() const { return m_displayFallbackMode; }
    void setDisplayFallbackMode(const QString &mode);

    QStringList displayIgnoredOutputs() const { return m_displayIgnoredOutputs; }
    void setDisplayIgnoredOutputs(const QStringList &prefixes);

    QString displayIgnoredOutputsText() const { return m_displayIgnoredOutputs.join(QStringLiteral(", ")); }
    void setDisplayIgnoredOutputsText(const QString &csv);

    QString displaySplitStateFile() const { return m_displaySplitStateFile; }
    void setDisplaySplitStateFile(const QString &fileName);

    QVariantMap displayDesktopModes() const { return m_displayDesktopModes; }
    Q_INVOKABLE QString displayDesktopModeForOutput(const QString &output) const;
    Q_INVOKABLE void setDisplayDesktopModeForOutput(const QString &output, const QString &mode);
    Q_INVOKABLE void clearDisplayDesktopModes();

    bool displayAvoidDci4k() const { return m_displayAvoidDci4k; }
    void setDisplayAvoidDci4k(bool avoid);

    int displayMinHealthyHz() const { return m_displayMinHealthyHz; }
    void setDisplayMinHealthyHz(int hz);

    int displayMaxDesktopHz() const { return m_displayMaxDesktopHz; }
    void setDisplayMaxDesktopHz(int hz);

    int displayCinema4kMinHeight() const { return m_displayCinema4kMinHeight; }
    void setDisplayCinema4kMinHeight(int height);

    QString displayCinemaHdMode() const { return m_displayCinemaHdMode; }
    void setDisplayCinemaHdMode(const QString &mode);

    QString displayCinemaUhdMode() const { return m_displayCinemaUhdMode; }
    void setDisplayCinemaUhdMode(const QString &mode);

    Q_INVOKABLE void resetDisplayDefaults();

    bool load();
    bool save() const;

Q_SIGNALS:
    void configChanged();

private:
    QString m_configPath;
    QString m_serverUrl;
    QString m_accessToken;
    QString m_userId;
    QString m_username;
    QString m_deviceId;

    bool m_autoSkipIntro = true;
    bool m_autoPlayNext = true;
    int m_nextUpCountdownSec = 10;
    int m_maxAutoPlayEpisodes = 3;
    int m_seekStepSec = 10;
#ifdef Q_OS_WIN
    QString m_displayModePolicy = QStringLiteral("off");
#else
    QString m_displayModePolicy = QStringLiteral("cinema");
#endif
    int m_modeSwitchDelayMs = 2000;
    bool m_useDisplayResample = true;
    QString m_introRegex = QStringLiteral(R"(^(intro|opening|op)\b)");
    QString m_outroRegex = QStringLiteral(R"(^(outro|ending|ed|credits)\b)");
#ifdef Q_OS_ANDROID
    double m_uiScaleMultiplier = 1.0;
    QString m_hdrToneMapping = QStringLiteral("bt.2446a-hq");
    QString m_frameGenMode = QStringLiteral("tscale-oversample");
#else
    double m_uiScaleMultiplier = 1.45;
    QString m_hdrToneMapping = QStringLiteral("auto");
    QString m_frameGenMode = QStringLiteral("off");
#endif
    bool m_hideWatchedEpisodes = false;
    QString m_losslessScalingMode = QStringLiteral("off");
    bool m_touchGesturesEnabled = true;
    QString m_windowMode = QStringLiteral("fullscreen");
    QString m_aiModelsDir;
    QString m_aiFrameGenModel;
    int m_aiFrameGenMultiplier = 2;
    QString m_aiUpscaleModel;

    QString m_displayDefaultOutput = QStringLiteral("DP-1");
    QString m_displayFallbackMode = QStringLiteral("2560x1440@119.998Hz");
    QStringList m_displayIgnoredOutputs{QStringLiteral("HEADLESS")};
    QString m_displaySplitStateFile = QStringLiteral("sway_split_state");
    QVariantMap m_displayDesktopModes;
    bool m_displayAvoidDci4k = true;
    int m_displayMinHealthyHz = 49;
    int m_displayMaxDesktopHz = 125;
    int m_displayCinema4kMinHeight = 1440;
    QString m_displayCinemaHdMode = QStringLiteral("1920x1080");
    QString m_displayCinemaUhdMode = QStringLiteral("3840x2160");
};
