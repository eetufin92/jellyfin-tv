#pragma once

#include <MpvAbstractItem>
#include <QString>
#include <QStringList>
#include <QVariantList>

class MpvPlayerItem : public MpvAbstractItem
{
    Q_OBJECT
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
    Q_PROPERTY(bool mediaLoaded READ mediaLoaded NOTIFY mediaLoadedChanged)
    Q_PROPERTY(int videoHeight READ videoHeight NOTIFY videoParamsChanged)
    Q_PROPERTY(double containerFps READ containerFps NOTIFY videoParamsChanged)
    Q_PROPERTY(int currentAid READ currentAid NOTIFY tracksChanged)
    Q_PROPERTY(int currentSid READ currentSid NOTIFY tracksChanged)
    Q_PROPERTY(double subDelay READ subDelay WRITE setSubDelay NOTIFY subDelayChanged)
    Q_PROPERTY(QVariantList audioTracks READ audioTracks NOTIFY tracksChanged)
    Q_PROPERTY(QVariantList subtitleTracks READ subtitleTracks NOTIFY tracksChanged)
    Q_PROPERTY(QString shaderProfile READ shaderProfile WRITE setShaderProfile NOTIFY shaderProfileChanged)
    Q_PROPERTY(double playbackSpeed READ playbackSpeed WRITE setPlaybackSpeed NOTIFY playbackSpeedChanged)
    Q_PROPERTY(double panscan READ panscan WRITE setPanscan NOTIFY panscanChanged)

public:
    explicit MpvPlayerItem(QQuickItem *parent = nullptr);

    double position() const { return m_position; }
    double duration() const { return m_duration; }
    bool paused() const { return m_paused; }
    bool mediaLoaded() const { return m_mediaLoaded; }
    int videoHeight() const { return m_videoHeight; }
    double containerFps() const { return m_containerFps; }
    int currentAid() const { return m_currentAid; }
    int currentSid() const { return m_currentSid; }
    double subDelay() const { return m_subDelay; }
    QVariantList audioTracks() const { return m_audioTracks; }
    QVariantList subtitleTracks() const { return m_subtitleTracks; }
    QString shaderProfile() const { return m_shaderProfile; }
    double playbackSpeed() const { return m_playbackSpeed; }
    double panscan() const { return m_panscan; }

    Q_INVOKABLE void loadMedia(const QString &url,
                               double startSeconds,
                               int aid,
                               int sid,
                               const QString &pendingExternalSubPath,
                               const QString &pendingExternalSubTitle,
                               const QString &pendingExternalSubLang,
                               const QString &shaderProfile,
                               bool startPaused = false);
    Q_INVOKABLE void stopMedia();
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void setPaused(bool pause);
    Q_INVOKABLE void seekAbsolute(double seconds);
    Q_INVOKABLE void seekRelative(double deltaSeconds);
    Q_INVOKABLE void selectAudioTrack(int aid);
    Q_INVOKABLE void selectSubtitleTrack(int sid);
    Q_INVOKABLE void addExternalSubtitle(const QString &localPath, const QString &title, const QString &lang, bool select = true);
    Q_INVOKABLE void setSubDelay(double seconds);
    Q_INVOKABLE void setShaderProfile(const QString &profile);
    Q_INVOKABLE void setDisplayResample(bool enabled);
    Q_INVOKABLE void setHdrToneMapping(const QString &mode);
    Q_INVOKABLE void setPlaybackSpeed(double speed);
    Q_INVOKABLE void setPanscan(double panscan);

Q_SIGNALS:
    void positionChanged();
    void durationChanged();
    void pausedChanged();
    void mediaLoadedChanged();
    void videoParamsChanged();
    void tracksChanged();
    void subDelayChanged();
    void shaderProfileChanged();
    void playbackSpeedChanged();
    void panscanChanged();
    void playbackReady();
    void playbackFinished();

private Q_SLOTS:
    void onMpvReady();
    void onPropertyChanged(const QString &property, const QVariant &value);
    void onFileLoaded();
    void onEndFile(const QString &reason);

private:
    QString resolveShaderDirectory() const;
    QStringList shaderFilesForProfile(const QString &profile) const;
    void applyShaders();
    void rebuildTrackLists(const QVariantList &rawTracks);

    bool m_ready = false;
    bool m_mediaLoaded = false;
    bool m_paused = false;
    bool m_eofSignaled = false;
    double m_position = 0.0;
    double m_duration = 0.0;
    int m_videoHeight = 0;
    double m_containerFps = 0.0;
    int m_currentAid = 0;
    int m_currentSid = 0;
    double m_subDelay = 0.0;
    QString m_shaderProfile = QStringLiteral("off");
    bool m_displayResample = true;
    QString m_hdrToneMapping = QStringLiteral("auto");
    double m_playbackSpeed = 1.0;
    double m_panscan = 0.0;

    QString m_pendingUrl;
    double m_pendingStart = 0.0;
    int m_pendingAid = 0;
    int m_pendingSid = 0;
    QString m_pendingExtSubPath;
    QString m_pendingExtSubTitle;
    QString m_pendingExtSubLang;
    bool m_pendingStartPaused = false;

    QVariantList m_audioTracks;
    QVariantList m_subtitleTracks;
};
