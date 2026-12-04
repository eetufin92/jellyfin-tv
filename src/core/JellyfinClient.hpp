#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QWebSocket>

#include <functional>

class AppConfig;
class ImageCache;

class JellyfinClient : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool wsConnected READ wsConnected NOTIFY wsConnectedChanged)
    Q_PROPERTY(bool isAdmin READ isAdmin NOTIFY userProfileChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorOccurred)
    Q_PROPERTY(QString quickConnectCode READ quickConnectCode NOTIFY quickConnectChanged)
    Q_PROPERTY(bool quickConnectPending READ quickConnectPending NOTIFY quickConnectChanged)

    Q_PROPERTY(QVariantList views READ views NOTIFY homeUpdated)
    Q_PROPERTY(QVariantList continueWatching READ continueWatching NOTIFY homeUpdated)
    Q_PROPERTY(QVariantList nextUp READ nextUp NOTIFY homeUpdated)
    Q_PROPERTY(QVariantList latestItems READ latestItems NOTIFY homeUpdated)

public:
    explicit JellyfinClient(AppConfig *config, ImageCache *imageCache, QObject *parent = nullptr);

    bool busy() const { return m_pendingRequests > 0; }
    bool wsConnected() const { return m_wsConnected; }
    bool isAdmin() const { return m_isAdmin; }
    QString lastError() const { return m_lastError; }
    QString quickConnectCode() const { return m_quickConnectCode; }
    bool quickConnectPending() const { return m_quickConnectPending; }

    QVariantList views() const { return m_views; }
    QVariantList continueWatching() const { return m_continueWatching; }
    QVariantList nextUp() const { return m_nextUp; }
    QVariantList latestItems() const { return m_latestItems; }

    Q_INVOKABLE void initialize();
    Q_INVOKABLE void login(const QString &serverUrl, const QString &username, const QString &password);
    Q_INVOKABLE void startQuickConnect(const QString &serverUrl);
    Q_INVOKABLE void cancelQuickConnect();
    Q_INVOKABLE void logout();

    Q_INVOKABLE void fetchHome();
    Q_INVOKABLE void fetchLibraryItems(const QString &parentId,
                                       const QString &includeItemTypes = QString(),
                                       const QString &sortBy = QStringLiteral("DateCreated,SortName"),
                                       const QString &sortOrder = QStringLiteral("Descending"),
                                       bool unwatchedOnly = false,
                                       int startIndex = 0,
                                       int limit = 80);
    Q_INVOKABLE void searchItems(const QString &query);
    Q_INVOKABLE void fetchItemDetail(const QString &itemId);
    Q_INVOKABLE void fetchSeasons(const QString &seriesId);
    Q_INVOKABLE void fetchEpisodes(const QString &seriesId, const QString &seasonId = QString());

    Q_INVOKABLE void setItemPlayed(const QString &itemId, bool played);
    Q_INVOKABLE void refreshLibrary();
    Q_INVOKABLE void refreshItem(const QString &itemId);

    Q_INVOKABLE QString imageUrl(const QString &itemId,
                                 const QString &imageType = QStringLiteral("Primary"),
                                 const QString &tag = QString(),
                                 int maxWidth = 420) const;

    // Low-level API helpers for PlaybackController
    void getJson(const QString &pathAndQuery, std::function<void(bool ok, const QJsonDocument &doc, int status)> cb);
    void postJson(const QString &pathAndQuery, const QJsonObject &body, std::function<void(bool ok, const QJsonDocument &doc, int status)> cb);
    void deleteRequest(const QString &pathAndQuery, std::function<void(bool ok, int status)> cb);
    QString buildAuthorizedUrl(const QString &pathAndQuery) const;
    QString authHeaderValue() const;
    QString cachedLibraryId(const QString &itemId, const QString &seriesId = QString()) const;
    void resolveLibraryId(const QString &itemId, const QString &seriesId, std::function<void(const QString &libraryId)> cb);

    QVariantMap itemToMap(const QJsonObject &obj) const;

Q_SIGNALS:
    void busyChanged();
    void wsConnectedChanged();
    void userProfileChanged();
    void errorOccurred(const QString &message);
    void loginSucceeded();
    void quickConnectChanged();

    void homeUpdated();
    void libraryItemsLoaded(const QString &parentId, const QVariantList &items, int totalCount, int startIndex);
    void searchResultsLoaded(const QString &query, const QVariantList &items);
    void itemDetailLoaded(const QVariantMap &item);
    void seasonsLoaded(const QString &seriesId, const QVariantList &seasons);
    void episodesLoaded(const QString &seriesId, const QString &seasonId, const QVariantList &episodes);
    void playedStateChanged(const QString &itemId, bool played);
    void libraryChangedRemotely();
    void toastRequested(const QString &message);

private:
    void setError(const QString &msg);
    void beginRequest();
    void endRequest();
    void fetchCurrentUser();
    void connectWebSocket();
    void disconnectWebSocket();
    void pollQuickConnect();
    void handleLoginResponse(const QString &serverUrl, const QJsonObject &root);

    static QString normalizeBaseUrl(const QString &raw);
    QNetworkRequest makeRequest(const QString &baseUrl, const QString &pathAndQuery, const QString &overrideToken = QString()) const;
    QVariantList arrayToItemList(const QJsonArray &arr) const;

    AppConfig *m_config;
    ImageCache *m_imageCache;
    QNetworkAccessManager m_nam;
    QWebSocket m_ws;
    QTimer m_wsReconnectTimer;
    QTimer m_wsRefreshDebounce;
    QTimer m_quickConnectTimer;

    int m_pendingRequests = 0;
    bool m_wsConnected = false;
    bool m_isAdmin = false;
    QString m_lastError;

    QString m_quickConnectServer;
    QString m_quickConnectSecret;
    QString m_quickConnectCode;
    bool m_quickConnectPending = false;

    QVariantList m_views;
    QVariantList m_continueWatching;
    QVariantList m_nextUp;
    QVariantList m_latestItems;
    QHash<QString, QString> m_itemLibraryMap;
};
