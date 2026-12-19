#pragma once

#include "PresetManager.hpp"
#include "SegmentMatcher.hpp"

#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class AppConfig;
class JellyfinClient;
class MpvPlayerItem;

class PlaybackController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool active READ active NOTIFY stateChanged)
    Q_PROPERTY(QString itemId READ itemId NOTIFY stateChanged)
    Q_PROPERTY(QString seriesId READ seriesId NOTIFY stateChanged)
    Q_PROPERTY(QString libraryId READ libraryId NOTIFY stateChanged)
    Q_PROPERTY(QString title READ title NOTIFY stateChanged)
    Q_PROPERTY(QString subtitle READ subtitle NOTIFY stateChanged)
    Q_PROPERTY(QString activePresetId READ activePresetId NOTIFY stateChanged)
    Q_PROPERTY(QVariantList chapters READ chapters NOTIFY stateChanged)
    Q_PROPERTY(QVariantList segments READ segments NOTIFY segmentsChanged)
    Q_PROPERTY(QVariantList mediaSources READ mediaSources NOTIFY stateChanged)
    Q_PROPERTY(QString activeMediaSourceId READ activeMediaSourceId NOTIFY stateChanged)

    Q_PROPERTY(QString activeSegmentType READ activeSegmentType NOTIFY segmentPromptChanged)
    Q_PROPERTY(bool showSkipButton READ showSkipButton NOTIFY segmentPromptChanged)
    Q_PROPERTY(bool showUndoSkipToast READ showUndoSkipToast NOTIFY segmentPromptChanged)
    Q_PROPERTY(double undoTargetSeconds READ undoTargetSeconds NOTIFY segmentPromptChanged)

    Q_PROPERTY(bool hasNextEpisode READ hasNextEpisode NOTIFY nextEpisodeChanged)
    Q_PROPERTY(QVariantMap nextEpisode READ nextEpisode NOTIFY nextEpisodeChanged)
    Q_PROPERTY(bool showUpNext READ showUpNext NOTIFY upNextChanged)
    Q_PROPERTY(int upNextCountdown READ upNextCountdown NOTIFY upNextChanged)
    Q_PROPERTY(bool waitingForDisplaySync READ waitingForDisplaySync NOTIFY displaySyncChanged)
    Q_PROPERTY(bool touchGesturesSupported READ touchGesturesSupported CONSTANT)
    Q_PROPERTY(QString sleepTimerMode READ sleepTimerMode NOTIFY sleepTimerChanged)
    Q_PROPERTY(int sleepTimerRemainingSec READ sleepTimerRemainingSec NOTIFY sleepTimerChanged)
    Q_PROPERTY(QString sleepTimerLabel READ sleepTimerLabel NOTIFY sleepTimerChanged)

public:
    explicit PlaybackController(AppConfig *config,
                                JellyfinClient *client,
                                PresetManager *presets,
                                QObject *parent = nullptr);
    ~PlaybackController() override;

    Q_INVOKABLE void attachPlayer(MpvPlayerItem *player);
    MpvPlayerItem *player() const { return m_player; }
    void setDisplayModeAvailable(bool available) { m_displayModeAvailable = available; }

    bool active() const { return m_active; }
    QString itemId() const { return m_itemId; }
    QString seriesId() const { return m_seriesId; }
    QString libraryId() const { return m_libraryId; }
    QString title() const { return m_title; }
    QString subtitle() const { return m_subtitle; }
    QString activePresetId() const { return m_activePresetId; }
    QVariantList chapters() const { return m_chapters; }
    QVariantList segments() const { return m_segmentsVariant; }
    QVariantList mediaSources() const { return m_mediaSources; }
    QString activeMediaSourceId() const { return m_activeMediaSourceId; }

    QString activeSegmentType() const { return m_activeSegmentType; }
    bool showSkipButton() const { return m_showSkipButton; }
    bool showUndoSkipToast() const { return m_showUndoSkipToast; }
    double undoTargetSeconds() const { return m_undoTargetSeconds; }

    bool hasNextEpisode() const { return !m_nextEpisode.isEmpty(); }
    QVariantMap nextEpisode() const { return m_nextEpisode; }
    bool showUpNext() const { return m_showUpNext; }
    int upNextCountdown() const { return m_upNextCountdown; }
    bool waitingForDisplaySync() const { return m_waitingForDisplaySync; }
    bool touchGesturesSupported() const { return m_touchGesturesSupported; }
    QString sleepTimerMode() const { return m_sleepTimerMode; }
    int sleepTimerRemainingSec() const { return m_sleepTimerRemainingSec; }
    QString sleepTimerLabel() const;

public Q_SLOTS:
    void handleDisplayModeSwitched(const QString &newMode, int delayMs);
    void handleDisplayModeNoSwitch();

    Q_INVOKABLE void playItem(const QString &itemId,
                              double resumeOverrideSeconds = -1.0,
                              const QString &mediaSourceId = QString());
    Q_INVOKABLE void switchMediaSource(const QString &mediaSourceId);
    Q_INVOKABLE void applyPresetNow(const QString &presetId, bool saveForSeries = false);
    Q_INVOKABLE void skipActiveSegment();
    Q_INVOKABLE void undoLastSkip();
    Q_INVOKABLE void playNextEpisode();
    Q_INVOKABLE void dismissUpNext();
    Q_INVOKABLE void jumpToChapter(int index);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void setKeepScreenOn(bool on);
    Q_INVOKABLE double getWindowBrightness() const;
    Q_INVOKABLE void setWindowBrightness(double level);
    Q_INVOKABLE void resetWindowBrightness();
    Q_INVOKABLE double getMediaVolume() const;
    Q_INVOKABLE void setMediaVolume(double level);
    Q_INVOKABLE void setSleepTimerMinutes(int minutes);
    Q_INVOKABLE void setSleepAfterEpisode();
    Q_INVOKABLE void clearSleepTimer();
    Q_INVOKABLE void noteUserActivity();

Q_SIGNALS:
    void stateChanged();
    void segmentsChanged();
    void segmentPromptChanged();
    void nextEpisodeChanged();
    void upNextChanged();
    void displaySyncChanged();
    void sleepTimerChanged();
    void playerOpened();
    void playerClosed();
    void playerAttached();
    void pausedChanged();
    void toastMessage(const QString &message);

private:
    void playItemInternal(const QString &itemId,
                          double resumeOverrideSeconds,
                          const QString &mediaSourceId,
                          bool automaticAdvance);
    void applyKeepScreenOn(bool on);
    void startPlaybackSession(const QJsonObject &itemObj,
                              const QJsonObject &playbackInfo,
                              double startSeconds,
                              const QString &preferredSourceId);
    void fetchMediaSegments(const QString &itemId);
    void fetchNextEpisode(const QVariantMap &itemMap);
    void evaluatePosition(double posSeconds);
    void reportStart();
    void reportProgress(bool isPaused);
    void reportStopped();
    void preloadExternalSubtitles(const QJsonObject &mediaSource, const ResolvedTracks &selected);

    AppConfig *m_config;
    JellyfinClient *m_client;
    PresetManager *m_presets;
    MpvPlayerItem *m_player = nullptr;
    QNetworkAccessManager m_subNam;

    bool m_active = false;
    QString m_itemId;
    QString m_seriesId;
    QString m_libraryId;
    QString m_title;
    QString m_subtitle;
    QString m_activePresetId;
    QString m_playSessionId;
    QString m_activeMediaSourceId;
    QVariantList m_chapters;
    QVariantList m_mediaSources;
    QJsonArray m_rawMediaSources;
    QJsonArray m_rawSegments;
    QList<MediaSegment> m_segments;
    QVariantList m_segmentsVariant;

    QString m_activeSegmentType;
    double m_activeSegmentEnd = 0.0;
    bool m_showSkipButton = false;
    bool m_showUndoSkipToast = false;
    double m_undoTargetSeconds = 0.0;
    QString m_lastAutoSkippedKey;

    QVariantMap m_nextEpisode;
    bool m_showUpNext = false;
    bool m_upNextDismissed = false;
    int m_upNextCountdown = 10;

    QTimer m_progressTimer;
    QTimer m_upNextTimer;
    QTimer m_undoToastTimer;
    QTimer m_displaySyncTimer;
    QTimer m_sleepTimer;
    bool m_waitingForDisplaySync = false;
    bool m_displayModeAvailable = false;
    bool m_touchGesturesSupported = false;
    bool m_keepScreenOn = false;
    QString m_sleepTimerMode = QStringLiteral("off");
    int m_sleepTimerRemainingSec = 0;
    int m_consecutiveAutoPlays = 0;
    double m_windowBrightness = -1.0;
    int m_lastSetVolumeStep = -1;
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    QProcess *m_linuxInhibitProc = nullptr;
#endif
};
