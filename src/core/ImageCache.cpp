#include "ImageCache.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>

static constexpr qint64 kMaxCacheBytes = 256LL * 1024LL * 1024LL; // 256 MiB

ImageCache::ImageCache(QObject *parent)
    : QObject(parent)
{
    m_cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                 + QStringLiteral("/jellyfin-tv/images");
    QDir().mkpath(m_cacheDir);
}

QString ImageCache::cacheFilePath(const QString &remoteUrl) const
{
    const QByteArray hash = QCryptographicHash::hash(remoteUrl.toUtf8(), QCryptographicHash::Sha256).toHex();
    return m_cacheDir + QLatin1Char('/') + QString::fromLatin1(hash) + QStringLiteral(".img");
}

QString ImageCache::resolve(const QString &remoteUrl)
{
    if (remoteUrl.isEmpty()) {
        return {};
    }
    if (remoteUrl.startsWith(QStringLiteral("file://")) || remoteUrl.startsWith(QStringLiteral("qrc:/"))) {
        return remoteUrl;
    }

    auto it = m_memIndex.constFind(remoteUrl);
    if (it != m_memIndex.constEnd() && QFileInfo::exists(QUrl(it.value()).toLocalFile())) {
        return it.value();
    }

    const QString localPath = cacheFilePath(remoteUrl);
    if (QFileInfo::exists(localPath)) {
        const QString fileUrl = QUrl::fromLocalFile(localPath).toString();
        m_memIndex.insert(remoteUrl, fileUrl);
        return fileUrl;
    }

    if (!m_inFlight.contains(remoteUrl)) {
        m_inFlight.insert(remoteUrl);
        QNetworkRequest req{QUrl(remoteUrl)};
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        QNetworkReply *reply = m_nam.get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply, remoteUrl, localPath]() {
            m_inFlight.remove(remoteUrl);
            reply->deleteLater();
            if (reply->error() != QNetworkReply::NoError) {
                return;
            }
            const QByteArray data = reply->readAll();
            if (data.isEmpty()) {
                return;
            }
            QDir().mkpath(m_cacheDir);
            QFile out(localPath + QStringLiteral(".tmp"));
            if (out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                out.write(data);
                out.close();
                QFile::remove(localPath);
                QFile::rename(localPath + QStringLiteral(".tmp"), localPath);
                const QString fileUrl = QUrl::fromLocalFile(localPath).toString();
                m_memIndex.insert(remoteUrl, fileUrl);
                Q_EMIT imageReady(remoteUrl, fileUrl);
                trimCacheIfNeeded();
            }
        });
    }

    return remoteUrl;
}

void ImageCache::clearCache()
{
    m_memIndex.clear();
    QDir dir(m_cacheDir);
    const QFileInfoList entries = dir.entryInfoList(QDir::Files);
    for (const QFileInfo &fi : entries) {
        QFile::remove(fi.absoluteFilePath());
    }
}

void ImageCache::trimCacheIfNeeded()
{
    QDir dir(m_cacheDir);
    QFileInfoList entries = dir.entryInfoList(QDir::Files, QDir::Time | QDir::Reversed);
    qint64 total = 0;
    for (const QFileInfo &fi : entries) {
        total += fi.size();
    }
    if (total <= kMaxCacheBytes) {
        return;
    }
    for (const QFileInfo &fi : entries) {
        if (total <= (kMaxCacheBytes * 3) / 4) {
            break;
        }
        total -= fi.size();
        QFile::remove(fi.absoluteFilePath());
    }
}
