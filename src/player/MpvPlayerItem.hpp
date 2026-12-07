#pragma once

#include <MpvAbstractItem>
#include <QElapsedTimer>
#include <QMetaObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include <atomic>

class MpvPlayerItem : public MpvAbstractItem
{
    Q_OBJECT
    Q_PROPERTY(double position READ position NOTIFY positionChanged)
    Q_PROPERTY(double duration READ duration NOTIFY durationChanged)
    Q_PROPERTY(bool paused READ paused NOTIFY pausedChanged)
    Q_PROPERTY(bool mediaLoaded READ mediaLoaded NOTIFY mediaLoadedChanged)
    Q_PROPERTY(int videoWidth READ videoWidth NOTIFY videoParamsChanged)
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
    Q_PROPERTY(QString frameGenMode READ frameGenMode WRITE setFrameGenMode NOTIFY frameGenModeChanged)
    Q_PROPERTY(double displayRefreshHz READ displayRefreshHz NOTIFY displayRefreshHzChanged)
    Q_PROPERTY(QString frameGenStats READ frameGenStats NOTIFY frameGenStatsChanged)
    Q_PROPERTY(QString aiFrameGenModel READ aiFrameGenModel WRITE setAiFrameGenModel NOTIFY aiConfigChanged)
    Q_PROPERTY(int aiFrameGenMultiplier READ aiFrameGenMultiplier WRITE setAiFrameGenMultiplier NOTIFY aiConfigChanged)
    Q_PROPERTY(QString aiUpscaleModel READ aiUpscaleModel WRITE setAiUpscaleModel NOTIFY aiConfigChanged)
    Q_PROPERTY(bool winAiActive READ winAiActive NOTIFY aiConfigChanged)
    Q_PROPERTY(QString winAiStats READ winAiStats NOTIFY winAiStatsChanged)

public:
    explicit MpvPlayerItem(QQuickItem *parent = nullptr);

    double position() const { return m_position; }
    double duration() const { return m_duration; }
    bool paused() const { return m_paused; }
    bool mediaLoaded() const { return m_mediaLoaded; }
    int videoWidth() const { return m_videoWidth; }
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
    QString frameGenMode() const { return m_frameGenMode; }
    double displayRefreshHz() const { return m_displayRefreshHz; }
    QString frameGenStats() const { return m_frameGenStats; }
    QString aiFrameGenModel() const { return m_aiFrameGenModel; }
    int aiFrameGenMultiplier() const { return m_aiFrameGenMultiplier; }
    QString aiUpscaleModel() const { return m_aiUpscaleModel; }
    bool winAiActive() const { return !m_aiFrameGenModel.isEmpty() || !m_aiUpscaleModel.isEmpty(); }
    QString winAiStats() const { return m_winAiStats; }

    void setFrameGenLoopActive(bool active) { m_frameGenLoopActive.store(active, std::memory_order_release); }
    void refreshDisplayHz();
#if defined(Q_OS_ANDROID) || defined(JELLYFIN_TV_HAS_ONNXRUNTIME)
    Renderer *createRenderer() const override;
    void onMpvFrameNeedsRender();
    void onRendererReady();
    void onWindowFrameSwapped();
    int takeTickCount() { return m_tickCounter.exchange(0, std::memory_order_acq_rel); }
    int takeSwapCount() { return m_swapCounter.exchange(0, std::memory_order_acq_rel); }
#endif
    void setFrameGenStats(const QString &stats);
    void setWinAiStats(const QString &stats);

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
    Q_INVOKABLE void setFrameGenMode(const QString &mode);
    Q_INVOKABLE void setAiFrameGenModel(const QString &model);
    Q_INVOKABLE void setAiFrameGenMultiplier(int multiplier);
    Q_INVOKABLE void setAiUpscaleModel(const QString &model);
    Q_INVOKABLE void tickFrameGen();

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
    void frameGenModeChanged();
    void displayRefreshHzChanged();
    void frameGenStatsChanged();
    void aiConfigChanged();
    void winAiStatsChanged();
    void playbackReady();
    void playbackFinished();

protected:
#if defined(Q_OS_ANDROID) || defined(JELLYFIN_TV_HAS_ONNXRUNTIME)
    void itemChange(ItemChange change, const ItemChangeData &value) override;
#endif

private Q_SLOTS:
    void onMpvReady();
    void onPropertyChanged(const QString &property, const QVariant &value);
    void onFileLoaded();
    void onEndFile(const QString &reason);

private:
    QString resolveShaderDirectory() const;
    QStringList shaderFilesForProfile(const QString &profile) const;
    void applyShaders();
    void applyInterpolationSettings();
    void setPreferredHighRefreshRate(bool enable);
    void ensureFrameSwappedConnection(QQuickWindow *win);
    void rebuildTrackLists(const QVariantList &rawTracks);

    bool m_ready = false;
    bool m_mediaLoaded = false;
    bool m_paused = false;
    bool m_eofSignaled = false;
    double m_position = 0.0;
    double m_duration = 0.0;
    int m_videoWidth = 0;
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
    QString m_frameGenMode = QStringLiteral("off");
    double m_displayRefreshHz = 60.0;
    QString m_frameGenStats;
    QString m_aiFrameGenModel;
    int m_aiFrameGenMultiplier = 2;
    QString m_aiUpscaleModel;
    QString m_winAiStats;
    std::atomic<bool> m_frameGenLoopActive{false};
    std::atomic<int> m_tickCounter{0};
    std::atomic<int> m_swapCounter{0};
    QMetaObject::Connection m_frameSwappedConn;

    QString m_pendingUrl;
    double m_pendingStart = 0.0;
    int m_pendingAid = 0;
    int m_pendingSid = 0;
    QString m_pendingExtSubPath;
    QString m_pendingExtSubTitle;
    QString m_pendingExtSubLang;
    bool m_pendingStartPaused = false;
    double m_resumeSeekTarget = 0.0;
    bool m_resumeSeekPending = false;
    bool m_resumeSeekReissued = false;
    double m_mpvReportedPos = 0.0;
    QElapsedTimer m_resumeGuardTimer;

    QVariantList m_audioTracks;
    QVariantList m_subtitleTracks;
};
