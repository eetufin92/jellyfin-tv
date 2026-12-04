#include "JellyfinClient.hpp"

#include "AppConfig.hpp"
#include "ImageCache.hpp"

#include <QJsonDocument>
#include <QNetworkReply>
#include <QUrl>
#include <QUrlQuery>

JellyfinClient::JellyfinClient(AppConfig *config, ImageCache *imageCache, QObject *parent)
    : QObject(parent)
    , m_config(config)
    , m_imageCache(imageCache)
{
    m_wsReconnectTimer.setSingleShot(true);
    m_wsReconnectTimer.setInterval(5000);
    connect(&m_wsReconnectTimer, &QTimer::timeout, this, &JellyfinClient::connectWebSocket);

    m_wsRefreshDebounce.setSingleShot(true);
    m_wsRefreshDebounce.setInterval(800);
    connect(&m_wsRefreshDebounce, &QTimer::timeout, this, [this]() {
        fetchHome();
        Q_EMIT libraryChangedRemotely();
    });

    m_quickConnectTimer.setInterval(2000);
    connect(&m_quickConnectTimer, &QTimer::timeout, this, &JellyfinClient::pollQuickConnect);

    connect(&m_ws, &QWebSocket::connected, this, [this]() {
        m_wsConnected = true;
        Q_EMIT wsConnectedChanged();
    });
    connect(&m_ws, &QWebSocket::disconnected, this, [this]() {
        if (m_wsConnected) {
            m_wsConnected = false;
            Q_EMIT wsConnectedChanged();
        }
        if (m_config->isAuthenticated()) {
            m_wsReconnectTimer.start();
        }
    });
    connect(&m_ws, &QWebSocket::textMessageReceived, this, [this](const QString &msg) {
        const QJsonObject obj = QJsonDocument::fromJson(msg.toUtf8()).object();
        const QString type = obj.value(QStringLiteral("MessageType")).toString();
        if (type == QStringLiteral("LibraryChanged") || type == QStringLiteral("UserDataChanged")) {
            m_wsRefreshDebounce.start();
        } else if (type == QStringLiteral("ForceKeepAlive")) {
            m_ws.sendTextMessage(QStringLiteral(R"({"MessageType":"KeepAlive"})"));
        }
    });
}

void JellyfinClient::initialize()
{
    if (m_config->isAuthenticated()) {
        fetchCurrentUser();
        connectWebSocket();
        fetchHome();
    }
}

QString JellyfinClient::normalizeBaseUrl(const QString &raw)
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

QString JellyfinClient::authHeaderValue() const
{
    QString hdr = QStringLiteral(R"(MediaBrowser Client="JellyfinTV", Device="SteamDeck", DeviceId="%1", Version="0.1.0")")
                      .arg(m_config->deviceId());
    if (!m_config->accessToken().isEmpty()) {
        hdr += QStringLiteral(R"(, Token="%1")").arg(m_config->accessToken());
    }
    return hdr;
}

QNetworkRequest JellyfinClient::makeRequest(const QString &baseUrl, const QString &pathAndQuery, const QString &overrideToken) const
{
    const QString full = baseUrl + (pathAndQuery.startsWith(QLatin1Char('/')) ? pathAndQuery : (QLatin1Char('/') + pathAndQuery));
    QNetworkRequest req{QUrl(full)};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setRawHeader("Accept", "application/json");
    if (overrideToken.isEmpty()) {
        req.setRawHeader("Authorization", authHeaderValue().toUtf8());
    } else {
        const QString hdr = QStringLiteral(R"(MediaBrowser Client="JellyfinTV", Device="SteamDeck", DeviceId="%1", Version="0.1.0", Token="%2")")
                                .arg(m_config->deviceId(), overrideToken);
        req.setRawHeader("Authorization", hdr.toUtf8());
    }
    req.setTransferTimeout(15000);
    return req;
}

QString JellyfinClient::buildAuthorizedUrl(const QString &pathAndQuery) const
{
    if (m_config->serverUrl().isEmpty()) {
        return {};
    }
    QString full = m_config->serverUrl()
                   + (pathAndQuery.startsWith(QLatin1Char('/')) ? pathAndQuery : (QLatin1Char('/') + pathAndQuery));
    if (!m_config->accessToken().isEmpty()) {
        full += (full.contains(QLatin1Char('?')) ? QStringLiteral("&api_key=") : QStringLiteral("?api_key="))
                + QString::fromLatin1(QUrl::toPercentEncoding(m_config->accessToken()));
    }
    return full;
}

void JellyfinClient::setError(const QString &msg)
{
    m_lastError = msg;
    Q_EMIT errorOccurred(msg);
}

void JellyfinClient::beginRequest()
{
    const bool wasBusy = busy();
    ++m_pendingRequests;
    if (!wasBusy) {
        Q_EMIT busyChanged();
    }
}

void JellyfinClient::endRequest()
{
    if (m_pendingRequests > 0) {
        --m_pendingRequests;
        if (m_pendingRequests == 0) {
            Q_EMIT busyChanged();
        }
    }
}

void JellyfinClient::getJson(const QString &pathAndQuery, std::function<void(bool, const QJsonDocument &, int)> cb)
{
    if (!m_config->isAuthenticated()) {
        cb(false, QJsonDocument(), 0);
        return;
    }
    beginRequest();
    QNetworkReply *reply = m_nam.get(makeRequest(m_config->serverUrl(), pathAndQuery));
    connect(reply, &QNetworkReply::finished, this, [this, reply, cb = std::move(cb)]() {
        endRequest();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray body = reply->readAll();
        const bool ok = (reply->error() == QNetworkReply::NoError);
        if (!ok && status == 401) {
            setError(QStringLiteral("Session expired. Please sign in again."));
        }
        reply->deleteLater();
        cb(ok, QJsonDocument::fromJson(body), status);
    });
}

void JellyfinClient::postJson(const QString &pathAndQuery, const QJsonObject &body, std::function<void(bool, const QJsonDocument &, int)> cb)
{
    if (!m_config->isAuthenticated()) {
        cb(false, QJsonDocument(), 0);
        return;
    }
    beginRequest();
    QNetworkReply *reply = m_nam.post(makeRequest(m_config->serverUrl(), pathAndQuery), QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, cb = std::move(cb)]() {
        endRequest();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray payload = reply->readAll();
        const bool ok = (reply->error() == QNetworkReply::NoError);
        reply->deleteLater();
        cb(ok, QJsonDocument::fromJson(payload), status);
    });
}

void JellyfinClient::deleteRequest(const QString &pathAndQuery, std::function<void(bool, int)> cb)
{
    if (!m_config->isAuthenticated()) {
        cb(false, 0);
        return;
    }
    beginRequest();
    QNetworkReply *reply = m_nam.deleteResource(makeRequest(m_config->serverUrl(), pathAndQuery));
    connect(reply, &QNetworkReply::finished, this, [this, reply, cb = std::move(cb)]() {
        endRequest();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool ok = (reply->error() == QNetworkReply::NoError);
        reply->deleteLater();
        cb(ok, status);
    });
}

void JellyfinClient::login(const QString &serverUrl, const QString &username, const QString &password)
{
    cancelQuickConnect();
    const QString base = normalizeBaseUrl(serverUrl);
    if (base.isEmpty() || username.trimmed().isEmpty()) {
        setError(QStringLiteral("Server URL and username are required."));
        return;
    }

    QJsonObject payload;
    payload.insert(QStringLiteral("Username"), username.trimmed());
    payload.insert(QStringLiteral("Pw"), password);

    beginRequest();
    QNetworkRequest req = makeRequest(base, QStringLiteral("/Users/AuthenticateByName"));
    req.setRawHeader("Authorization",
                     QStringLiteral(R"(MediaBrowser Client="JellyfinTV", Device="SteamDeck", DeviceId="%1", Version="0.1.0")")
                         .arg(m_config->deviceId())
                         .toUtf8());
    QNetworkReply *reply = m_nam.post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [this, reply, base]() {
        endRequest();
        const QByteArray raw = reply->readAll();
        const auto err = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();

        if (err != QNetworkReply::NoError) {
            setError(QStringLiteral("Login failed: %1").arg(errStr));
            return;
        }
        const QJsonObject root = QJsonDocument::fromJson(raw).object();
        handleLoginResponse(base, root);
    });
}

void JellyfinClient::startQuickConnect(const QString &serverUrl)
{
    cancelQuickConnect();
    const QString base = normalizeBaseUrl(serverUrl);
    if (base.isEmpty()) {
        setError(QStringLiteral("Enter your Jellyfin server URL first."));
        return;
    }
    m_quickConnectServer = base;

    beginRequest();
    QNetworkRequest req = makeRequest(base, QStringLiteral("/QuickConnect/Initiate"));
    req.setRawHeader("Authorization",
                     QStringLiteral(R"(MediaBrowser Client="JellyfinTV", Device="SteamDeck", DeviceId="%1", Version="0.1.0")")
                         .arg(m_config->deviceId())
                         .toUtf8());
    QNetworkReply *reply = m_nam.post(req, QByteArray());
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        endRequest();
        const QByteArray raw = reply->readAll();
        const auto err = reply->error();
        const QString errStr = reply->errorString();
        reply->deleteLater();

        if (err != QNetworkReply::NoError) {
            setError(QStringLiteral("Quick Connect unavailable: %1").arg(errStr));
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(raw).object();
        m_quickConnectSecret = obj.value(QStringLiteral("Secret")).toString();
        m_quickConnectCode = obj.value(QStringLiteral("Code")).toString();
        if (m_quickConnectSecret.isEmpty() || m_quickConnectCode.isEmpty()) {
            setError(QStringLiteral("Quick Connect returned an invalid response."));
            return;
        }
        m_quickConnectPending = true;
        Q_EMIT quickConnectChanged();
        m_quickConnectTimer.start();
    });
}

void JellyfinClient::pollQuickConnect()
{
    if (!m_quickConnectPending || m_quickConnectSecret.isEmpty()) {
        m_quickConnectTimer.stop();
        return;
    }

    const QString path = QStringLiteral("/QuickConnect/Connect?secret=")
                         + QString::fromLatin1(QUrl::toPercentEncoding(m_quickConnectSecret));
    QNetworkRequest req = makeRequest(m_quickConnectServer, path);
    req.setRawHeader("Authorization",
                     QStringLiteral(R"(MediaBrowser Client="JellyfinTV", Device="SteamDeck", DeviceId="%1", Version="0.1.0")")
                         .arg(m_config->deviceId())
                         .toUtf8());
    QNetworkReply *reply = m_nam.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        const QByteArray raw = reply->readAll();
        const bool ok = (reply->error() == QNetworkReply::NoError);
        reply->deleteLater();
        if (!ok) {
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(raw).object();
        if (!obj.value(QStringLiteral("Authenticated")).toBool(false)) {
            return;
        }
        m_quickConnectTimer.stop();
        QJsonObject body;
        body.insert(QStringLiteral("Secret"), m_quickConnectSecret);
        QNetworkRequest authReq = makeRequest(m_quickConnectServer, QStringLiteral("/Users/AuthenticateWithQuickConnect"));
        authReq.setRawHeader("Authorization",
                             QStringLiteral(R"(MediaBrowser Client="JellyfinTV", Device="SteamDeck", DeviceId="%1", Version="0.1.0")")
                                 .arg(m_config->deviceId())
                                 .toUtf8());
        QNetworkReply *authReply = m_nam.post(authReq, QJsonDocument(body).toJson(QJsonDocument::Compact));
        connect(authReply, &QNetworkReply::finished, this, [this, authReply]() {
            const QByteArray authRaw = authReply->readAll();
            const bool authOk = (authReply->error() == QNetworkReply::NoError);
            const QString errStr = authReply->errorString();
            authReply->deleteLater();
            const QString base = m_quickConnectServer;
            cancelQuickConnect();
            if (!authOk) {
                setError(QStringLiteral("Quick Connect authentication failed: %1").arg(errStr));
                return;
            }
            handleLoginResponse(base, QJsonDocument::fromJson(authRaw).object());
        });
    });
}

void JellyfinClient::cancelQuickConnect()
{
    m_quickConnectTimer.stop();
    const bool changed = m_quickConnectPending || !m_quickConnectCode.isEmpty();
    m_quickConnectPending = false;
    m_quickConnectSecret.clear();
    m_quickConnectCode.clear();
    if (changed) {
        Q_EMIT quickConnectChanged();
    }
}

void JellyfinClient::handleLoginResponse(const QString &serverUrl, const QJsonObject &root)
{
    const QString token = root.value(QStringLiteral("AccessToken")).toString();
    const QJsonObject user = root.value(QStringLiteral("User")).toObject();
    const QString userId = user.value(QStringLiteral("Id")).toString();
    const QString username = user.value(QStringLiteral("Name")).toString();
    if (token.isEmpty() || userId.isEmpty()) {
        setError(QStringLiteral("Invalid authentication payload from Jellyfin server."));
        return;
    }

    m_isAdmin = user.value(QStringLiteral("Policy")).toObject().value(QStringLiteral("IsAdministrator")).toBool(false);
    Q_EMIT userProfileChanged();

    m_config->setSession(serverUrl, token, userId, username);
    connectWebSocket();
    fetchHome();
    Q_EMIT loginSucceeded();
}

void JellyfinClient::logout()
{
    cancelQuickConnect();
    disconnectWebSocket();
    m_views.clear();
    m_continueWatching.clear();
    m_nextUp.clear();
    m_latestItems.clear();
    m_isAdmin = false;
    Q_EMIT userProfileChanged();
    Q_EMIT homeUpdated();
    m_config->clearSession();
}

void JellyfinClient::fetchCurrentUser()
{
    getJson(QStringLiteral("/Users/Me"), [this](bool ok, const QJsonDocument &doc, int) {
        if (!ok) return;
        const bool admin = doc.object().value(QStringLiteral("Policy")).toObject().value(QStringLiteral("IsAdministrator")).toBool(false);
        if (m_isAdmin != admin) {
            m_isAdmin = admin;
            Q_EMIT userProfileChanged();
        }
    });
}

void JellyfinClient::connectWebSocket()
{
    if (!m_config->isAuthenticated()) return;
    if (m_ws.state() == QAbstractSocket::ConnectedState || m_ws.state() == QAbstractSocket::ConnectingState) {
        return;
    }
    QUrl wsUrl(m_config->serverUrl());
    wsUrl.setScheme(wsUrl.scheme() == QStringLiteral("https") ? QStringLiteral("wss") : QStringLiteral("ws"));
    wsUrl.setPath(wsUrl.path() + QStringLiteral("/socket"));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("api_key"), m_config->accessToken());
    q.addQueryItem(QStringLiteral("deviceId"), m_config->deviceId());
    wsUrl.setQuery(q);
    QNetworkRequest req(wsUrl);
    req.setRawHeader("Authorization", authHeaderValue().toUtf8());
    req.setRawHeader("Origin", m_config->serverUrl().toUtf8());
    m_ws.open(req);
}

void JellyfinClient::disconnectWebSocket()
{
    m_wsReconnectTimer.stop();
    m_ws.close();
}

void JellyfinClient::fetchHome()
{
    if (!m_config->isAuthenticated()) return;
    const QString uid = m_config->userId();

    getJson(QStringLiteral("/UserViews?userId=%1").arg(uid), [this](bool ok, const QJsonDocument &doc, int) {
        if (!ok) return;
        m_views = arrayToItemList(doc.object().value(QStringLiteral("Items")).toArray());
        Q_EMIT homeUpdated();
    });

    getJson(QStringLiteral("/Users/%1/Items/Resume?Limit=24&Recursive=true&Fields=PrimaryImageAspectRatio,Chapters,MediaSources,UserData,Overview&MediaTypes=Video&EnableImageTypes=Primary,Backdrop,Thumb").arg(uid),
            [this](bool ok, const QJsonDocument &doc, int) {
                if (!ok) return;
                m_continueWatching = arrayToItemList(doc.object().value(QStringLiteral("Items")).toArray());
                Q_EMIT homeUpdated();
            });

    getJson(QStringLiteral("/Shows/NextUp?UserId=%1&Limit=24&Fields=PrimaryImageAspectRatio,Chapters,MediaSources,UserData,Overview&EnableImageTypes=Primary,Backdrop,Thumb").arg(uid),
            [this](bool ok, const QJsonDocument &doc, int) {
                if (!ok) return;
                m_nextUp = arrayToItemList(doc.object().value(QStringLiteral("Items")).toArray());
                Q_EMIT homeUpdated();
            });

    getJson(QStringLiteral("/Items/Latest?UserId=%1&Limit=24&Fields=PrimaryImageAspectRatio,UserData,Overview&IncludeItemTypes=Movie,Series").arg(uid),
            [this](bool ok, const QJsonDocument &doc, int) {
                if (!ok) return;
                m_latestItems = arrayToItemList(doc.array());
                Q_EMIT homeUpdated();
            });
}

void JellyfinClient::fetchLibraryItems(const QString &parentId,
                                       const QString &includeItemTypes,
                                       const QString &sortBy,
                                       const QString &sortOrder,
                                       bool unwatchedOnly,
                                       int startIndex,
                                       int limit)
{
    if (!m_config->isAuthenticated()) return;
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("UserId"), m_config->userId());
    if (!parentId.isEmpty()) q.addQueryItem(QStringLiteral("ParentId"), parentId);
    if (!includeItemTypes.isEmpty()) q.addQueryItem(QStringLiteral("IncludeItemTypes"), includeItemTypes);
    q.addQueryItem(QStringLiteral("Recursive"), QStringLiteral("true"));
    q.addQueryItem(QStringLiteral("SortBy"), sortBy);
    q.addQueryItem(QStringLiteral("SortOrder"), sortOrder);
    if (unwatchedOnly) q.addQueryItem(QStringLiteral("Filters"), QStringLiteral("IsUnplayed"));
    q.addQueryItem(QStringLiteral("StartIndex"), QString::number(startIndex));
    q.addQueryItem(QStringLiteral("Limit"), QString::number(limit));
    q.addQueryItem(QStringLiteral("Fields"), QStringLiteral("PrimaryImageAspectRatio,UserData,Overview,Genres"));

    getJson(QStringLiteral("/Items?") + q.toString(QUrl::FullyEncoded),
            [this, parentId, startIndex](bool ok, const QJsonDocument &doc, int) {
                if (!ok) return;
                const QJsonObject root = doc.object();
                const int total = root.value(QStringLiteral("TotalRecordCount")).toInt();
                const QVariantList items = arrayToItemList(root.value(QStringLiteral("Items")).toArray());
                if (!parentId.isEmpty()) {
                    for (const QVariant &iv : items) {
                        const QVariantMap im = iv.toMap();
                        const QString iid = im.value(QStringLiteral("id")).toString();
                        if (!iid.isEmpty()) m_itemLibraryMap.insert(iid, parentId);
                    }
                }
                Q_EMIT libraryItemsLoaded(parentId, items, total, startIndex);
            });
}

void JellyfinClient::searchItems(const QString &query)
{
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        Q_EMIT searchResultsLoaded(trimmed, {});
        return;
    }
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("UserId"), m_config->userId());
    q.addQueryItem(QStringLiteral("SearchTerm"), trimmed);
    q.addQueryItem(QStringLiteral("Recursive"), QStringLiteral("true"));
    q.addQueryItem(QStringLiteral("IncludeItemTypes"), QStringLiteral("Movie,Series,Episode"));
    q.addQueryItem(QStringLiteral("Limit"), QStringLiteral("45"));
    q.addQueryItem(QStringLiteral("Fields"), QStringLiteral("PrimaryImageAspectRatio,UserData,Overview"));

    getJson(QStringLiteral("/Items?") + q.toString(QUrl::FullyEncoded),
            [this, trimmed](bool ok, const QJsonDocument &doc, int) {
                if (!ok) return;
                Q_EMIT searchResultsLoaded(trimmed, arrayToItemList(doc.object().value(QStringLiteral("Items")).toArray()));
            });
}

QString JellyfinClient::cachedLibraryId(const QString &itemId, const QString &seriesId) const
{
    if (!itemId.isEmpty() && m_itemLibraryMap.contains(itemId)) {
        return m_itemLibraryMap.value(itemId);
    }
    if (!seriesId.isEmpty() && m_itemLibraryMap.contains(seriesId)) {
        return m_itemLibraryMap.value(seriesId);
    }
    return {};
}

void JellyfinClient::resolveLibraryId(const QString &itemId, const QString &seriesId, std::function<void(const QString &)> cb)
{
    const QString cached = cachedLibraryId(itemId, seriesId);
    if (!cached.isEmpty()) {
        cb(cached);
        return;
    }
    if (itemId.isEmpty()) {
        cb(QString());
        return;
    }
    getJson(QStringLiteral("/Items/%1/Ancestors?UserId=%2").arg(itemId, m_config->userId()),
            [this, itemId, seriesId, cb = std::move(cb)](bool ok, const QJsonDocument &doc, int) {
                QString libId;
                if (ok) {
                    const QJsonArray arr = doc.array();
                    for (const QJsonValue &v : arr) {
                        const QJsonObject o = v.toObject();
                        if (o.value(QStringLiteral("Type")).toString() == QStringLiteral("CollectionFolder")) {
                            libId = o.value(QStringLiteral("Id")).toString();
                            break;
                        }
                    }
                }
                if (!libId.isEmpty()) {
                    m_itemLibraryMap.insert(itemId, libId);
                    if (!seriesId.isEmpty()) m_itemLibraryMap.insert(seriesId, libId);
                }
                cb(libId);
            });
}

void JellyfinClient::fetchItemDetail(const QString &itemId)
{
    if (itemId.isEmpty()) return;
    const QString path = QStringLiteral("/Items/%1?UserId=%2&Fields=Chapters,MediaSources,Overview,Genres,People,UserData,ParentId,SeriesId,PrimaryImageAspectRatio")
                             .arg(itemId, m_config->userId());
    getJson(path, [this, itemId](bool ok, const QJsonDocument &doc, int) {
        if (!ok) return;
        QVariantMap map = itemToMap(doc.object());
        const QString sId = map.value(QStringLiteral("seriesId")).toString();
        const QString cachedLib = cachedLibraryId(itemId, sId);
        if (!cachedLib.isEmpty()) {
            map.insert(QStringLiteral("libraryId"), cachedLib);
            Q_EMIT itemDetailLoaded(map);
        } else {
            resolveLibraryId(itemId, sId, [this, map](const QString &libId) mutable {
                if (!libId.isEmpty()) {
                    map.insert(QStringLiteral("libraryId"), libId);
                }
                Q_EMIT itemDetailLoaded(map);
            });
        }
    });
}

void JellyfinClient::fetchSeasons(const QString &seriesId)
{
    if (seriesId.isEmpty()) return;
    const QString path = QStringLiteral("/Shows/%1/Seasons?UserId=%2&Fields=PrimaryImageAspectRatio,UserData")
                             .arg(seriesId, m_config->userId());
    getJson(path, [this, seriesId](bool ok, const QJsonDocument &doc, int) {
        if (!ok) return;
        Q_EMIT seasonsLoaded(seriesId, arrayToItemList(doc.object().value(QStringLiteral("Items")).toArray()));
    });
}

void JellyfinClient::fetchEpisodes(const QString &seriesId, const QString &seasonId)
{
    if (seriesId.isEmpty()) return;
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("UserId"), m_config->userId());
    if (!seasonId.isEmpty()) q.addQueryItem(QStringLiteral("SeasonId"), seasonId);
    q.addQueryItem(QStringLiteral("Fields"), QStringLiteral("Chapters,MediaSources,Overview,UserData,PrimaryImageAspectRatio"));

    getJson(QStringLiteral("/Shows/%1/Episodes?").arg(seriesId) + q.toString(QUrl::FullyEncoded),
            [this, seriesId, seasonId](bool ok, const QJsonDocument &doc, int) {
                if (!ok) return;
                Q_EMIT episodesLoaded(seriesId, seasonId, arrayToItemList(doc.object().value(QStringLiteral("Items")).toArray()));
            });
}

void JellyfinClient::setItemPlayed(const QString &itemId, bool played)
{
    if (itemId.isEmpty()) return;
    const QString path = QStringLiteral("/UserPlayedItems/%1").arg(itemId);
    if (played) {
        postJson(path, QJsonObject(), [this, itemId](bool ok, const QJsonDocument &, int) {
            if (ok) {
                Q_EMIT playedStateChanged(itemId, true);
                fetchHome();
            }
        });
    } else {
        deleteRequest(path, [this, itemId](bool ok, int) {
            if (ok) {
                Q_EMIT playedStateChanged(itemId, false);
                fetchHome();
            }
        });
    }
}

void JellyfinClient::refreshLibrary()
{
    fetchHome();
    if (m_isAdmin) {
        postJson(QStringLiteral("/Library/Refresh"), QJsonObject(), [this](bool ok, const QJsonDocument &, int) {
            if (ok) {
                Q_EMIT toastRequested(QStringLiteral("Library scan started on server"));
            }
        });
    } else {
        Q_EMIT toastRequested(QStringLiteral("Refreshed home shelves"));
    }
}

void JellyfinClient::refreshItem(const QString &itemId)
{
    if (itemId.isEmpty()) return;
    if (m_isAdmin) {
        postJson(QStringLiteral("/Items/%1/Refresh?metadataRefreshMode=Default&imageRefreshMode=Default").arg(itemId),
                 QJsonObject(),
                 [this, itemId](bool ok, const QJsonDocument &, int) {
                     if (ok) {
                         Q_EMIT toastRequested(QStringLiteral("Metadata refresh queued"));
                         fetchItemDetail(itemId);
                     }
                 });
    } else {
        fetchItemDetail(itemId);
    }
}

QString JellyfinClient::imageUrl(const QString &itemId, const QString &imageType, const QString &tag, int maxWidth) const
{
    if (itemId.isEmpty() || m_config->serverUrl().isEmpty()) {
        return {};
    }
    QString url = QStringLiteral("%1/Items/%2/Images/%3?maxWidth=%4&quality=90")
                      .arg(m_config->serverUrl(), itemId, imageType)
                      .arg(maxWidth);
    if (!tag.isEmpty()) {
        url += QStringLiteral("&tag=") + tag;
    }
    return m_imageCache ? m_imageCache->resolve(url) : url;
}

QVariantList JellyfinClient::arrayToItemList(const QJsonArray &arr) const
{
    QVariantList out;
    out.reserve(arr.size());
    for (const QJsonValue &val : arr) {
        out.append(itemToMap(val.toObject()));
    }
    return out;
}

QVariantMap JellyfinClient::itemToMap(const QJsonObject &obj) const
{
    QVariantMap m;
    const QString id = obj.value(QStringLiteral("Id")).toString();
    const QString type = obj.value(QStringLiteral("Type")).toString();
    const QJsonObject userData = obj.value(QStringLiteral("UserData")).toObject();
    const QJsonObject imageTags = obj.value(QStringLiteral("ImageTags")).toObject();

    m.insert(QStringLiteral("id"), id);
    m.insert(QStringLiteral("name"), obj.value(QStringLiteral("Name")).toString());
    m.insert(QStringLiteral("type"), type);
    m.insert(QStringLiteral("collectionType"), obj.value(QStringLiteral("CollectionType")).toString());
    const QString seriesId = obj.value(QStringLiteral("SeriesId")).toString();
    const QString parentId = obj.value(QStringLiteral("ParentId")).toString();
    m.insert(QStringLiteral("seriesId"), seriesId);
    m.insert(QStringLiteral("seriesName"), obj.value(QStringLiteral("SeriesName")).toString());
    m.insert(QStringLiteral("seasonId"), obj.value(QStringLiteral("SeasonId")).toString());
    m.insert(QStringLiteral("parentId"), parentId);
    const QString libId = cachedLibraryId(id, seriesId);
    m.insert(QStringLiteral("libraryId"), libId.isEmpty() ? parentId : libId);
    m.insert(QStringLiteral("indexNumber"), obj.value(QStringLiteral("IndexNumber")).toInt(-1));
    m.insert(QStringLiteral("parentIndexNumber"), obj.value(QStringLiteral("ParentIndexNumber")).toInt(-1));
    m.insert(QStringLiteral("productionYear"), obj.value(QStringLiteral("ProductionYear")).toInt(0));
    m.insert(QStringLiteral("communityRating"), obj.value(QStringLiteral("CommunityRating")).toDouble(0.0));
    m.insert(QStringLiteral("officialRating"), obj.value(QStringLiteral("OfficialRating")).toString());
    m.insert(QStringLiteral("overview"), obj.value(QStringLiteral("Overview")).toString());
    m.insert(QStringLiteral("runTimeTicks"), obj.value(QStringLiteral("RunTimeTicks")).toVariant().toLongLong());
    m.insert(QStringLiteral("playbackPositionTicks"), userData.value(QStringLiteral("PlaybackPositionTicks")).toVariant().toLongLong());
    m.insert(QStringLiteral("played"), userData.value(QStringLiteral("Played")).toBool(false));
    m.insert(QStringLiteral("playedPercentage"), userData.value(QStringLiteral("PlayedPercentage")).toDouble(0.0));
    m.insert(QStringLiteral("unplayedItemCount"), userData.value(QStringLiteral("UnplayedItemCount")).toInt(0));

    QStringList genres;
    for (const QJsonValue &g : obj.value(QStringLiteral("Genres")).toArray()) {
        genres.append(g.toString());
    }
    m.insert(QStringLiteral("genres"), genres.join(QStringLiteral(" • ")));

    // Resolve primary/thumb/backdrop image URLs cleanly
    const QString primaryTag = imageTags.value(QStringLiteral("Primary")).toString();
    const QString thumbTag = imageTags.value(QStringLiteral("Thumb")).toString();
    QString posterUrl;
    if (!primaryTag.isEmpty()) {
        posterUrl = imageUrl(id, QStringLiteral("Primary"), primaryTag, 420);
    } else if (!obj.value(QStringLiteral("SeriesPrimaryImageTag")).toString().isEmpty()
               && !obj.value(QStringLiteral("SeriesId")).toString().isEmpty()) {
        posterUrl = imageUrl(obj.value(QStringLiteral("SeriesId")).toString(),
                             QStringLiteral("Primary"),
                             obj.value(QStringLiteral("SeriesPrimaryImageTag")).toString(),
                             420);
    }
    m.insert(QStringLiteral("posterUrl"), posterUrl);

    QString thumbUrl;
    if (!thumbTag.isEmpty()) {
        thumbUrl = imageUrl(id, QStringLiteral("Thumb"), thumbTag, 640);
    } else if (!obj.value(QStringLiteral("ParentThumbImageTag")).toString().isEmpty()
               && !obj.value(QStringLiteral("ParentThumbItemId")).toString().isEmpty()) {
        thumbUrl = imageUrl(obj.value(QStringLiteral("ParentThumbItemId")).toString(),
                            QStringLiteral("Thumb"),
                            obj.value(QStringLiteral("ParentThumbImageTag")).toString(),
                            640);
    } else if (!primaryTag.isEmpty()) {
        thumbUrl = imageUrl(id, QStringLiteral("Primary"), primaryTag, 640);
    } else {
        thumbUrl = posterUrl;
    }
    m.insert(QStringLiteral("thumbUrl"), thumbUrl);

    QString backdropUrl;
    const QJsonArray backdropTags = obj.value(QStringLiteral("BackdropImageTags")).toArray();
    if (!backdropTags.isEmpty()) {
        backdropUrl = imageUrl(id, QStringLiteral("Backdrop"), backdropTags.first().toString(), 1920);
    } else if (!obj.value(QStringLiteral("ParentBackdropItemId")).toString().isEmpty()
               && !obj.value(QStringLiteral("ParentBackdropImageTags")).toArray().isEmpty()) {
        backdropUrl = imageUrl(obj.value(QStringLiteral("ParentBackdropItemId")).toString(),
                               QStringLiteral("Backdrop"),
                               obj.value(QStringLiteral("ParentBackdropImageTags")).toArray().first().toString(),
                               1920);
    }
    m.insert(QStringLiteral("backdropUrl"), backdropUrl);

    // Chapters (includes .chapters.txt parsed by Jellyfin server)
    QVariantList chapters;
    const QJsonArray chArr = obj.value(QStringLiteral("Chapters")).toArray();
    for (int i = 0; i < chArr.size(); ++i) {
        const QJsonObject ch = chArr.at(i).toObject();
        QVariantMap cm;
        const qint64 ticks = ch.value(QStringLiteral("StartPositionTicks")).toVariant().toLongLong();
        cm.insert(QStringLiteral("index"), i);
        cm.insert(QStringLiteral("name"), ch.value(QStringLiteral("Name")).toString());
        cm.insert(QStringLiteral("startSeconds"), static_cast<double>(ticks) / 10000000.0);
        chapters.append(cm);
    }
    m.insert(QStringLiteral("chapters"), chapters);

    // MediaSources (for version picking & Media Info panel)
    QVariantList sources;
    const QJsonArray srcArr = obj.value(QStringLiteral("MediaSources")).toArray();
    for (const QJsonValue &sv : srcArr) {
        const QJsonObject so = sv.toObject();
        QVariantMap sm;
        sm.insert(QStringLiteral("id"), so.value(QStringLiteral("Id")).toString());
        sm.insert(QStringLiteral("name"), so.value(QStringLiteral("Name")).toString());
        sm.insert(QStringLiteral("container"), so.value(QStringLiteral("Container")).toString());
        sm.insert(QStringLiteral("bitrate"), so.value(QStringLiteral("Bitrate")).toVariant().toLongLong());
        sm.insert(QStringLiteral("size"), so.value(QStringLiteral("Size")).toVariant().toLongLong());

        QVariantList streamsList;
        const QJsonArray stArr = so.value(QStringLiteral("MediaStreams")).toArray();
        for (const QJsonValue &stv : stArr) {
            const QJsonObject sto = stv.toObject();
            QVariantMap stm;
            stm.insert(QStringLiteral("type"), sto.value(QStringLiteral("Type")).toString());
            stm.insert(QStringLiteral("title"), sto.value(QStringLiteral("Title")).toString());
            stm.insert(QStringLiteral("displayTitle"), sto.value(QStringLiteral("DisplayTitle")).toString());
            stm.insert(QStringLiteral("language"), sto.value(QStringLiteral("Language")).toString());
            stm.insert(QStringLiteral("codec"), sto.value(QStringLiteral("Codec")).toString());
            stm.insert(QStringLiteral("profile"), sto.value(QStringLiteral("Profile")).toString());
            stm.insert(QStringLiteral("level"), sto.value(QStringLiteral("Level")).toInt(0));
            stm.insert(QStringLiteral("width"), sto.value(QStringLiteral("Width")).toInt(0));
            stm.insert(QStringLiteral("height"), sto.value(QStringLiteral("Height")).toInt(0));
            stm.insert(QStringLiteral("aspectRatio"), sto.value(QStringLiteral("AspectRatio")).toString());
            stm.insert(QStringLiteral("fps"), sto.value(QStringLiteral("RealFrameRate")).toDouble(sto.value(QStringLiteral("AverageFrameRate")).toDouble(0.0)));
            stm.insert(QStringLiteral("bitRate"), sto.value(QStringLiteral("BitRate")).toInt(0));
            stm.insert(QStringLiteral("bitDepth"), sto.value(QStringLiteral("BitDepth")).toInt(0));
            stm.insert(QStringLiteral("videoRange"), sto.value(QStringLiteral("VideoRange")).toString());
            stm.insert(QStringLiteral("colorSpace"), sto.value(QStringLiteral("ColorSpace")).toString());
            stm.insert(QStringLiteral("pixelFormat"), sto.value(QStringLiteral("PixelFormat")).toString());
            stm.insert(QStringLiteral("channelLayout"), sto.value(QStringLiteral("ChannelLayout")).toString());
            stm.insert(QStringLiteral("channels"), sto.value(QStringLiteral("Channels")).toInt(0));
            stm.insert(QStringLiteral("sampleRate"), sto.value(QStringLiteral("SampleRate")).toInt(0));
            stm.insert(QStringLiteral("isDefault"), sto.value(QStringLiteral("IsDefault")).toBool(false));
            stm.insert(QStringLiteral("isForced"), sto.value(QStringLiteral("IsForced")).toBool(false));
            stm.insert(QStringLiteral("isExternal"), sto.value(QStringLiteral("IsExternal")).toBool(false));
            streamsList.append(stm);
        }
        sm.insert(QStringLiteral("streams"), streamsList);
        sources.append(sm);
    }
    m.insert(QStringLiteral("mediaSources"), sources);

    return m;
}
