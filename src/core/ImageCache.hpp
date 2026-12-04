#pragma once

#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QString>

class ImageCache : public QObject
{
    Q_OBJECT
public:
    explicit ImageCache(QObject *parent = nullptr);

    Q_INVOKABLE QString resolve(const QString &remoteUrl);
    Q_INVOKABLE void clearCache();

Q_SIGNALS:
    void imageReady(const QString &remoteUrl, const QString &localFileUrl);

private:
    QString cacheFilePath(const QString &remoteUrl) const;
    void trimCacheIfNeeded();

    QString m_cacheDir;
    QNetworkAccessManager m_nam;
    QSet<QString> m_inFlight;
    QHash<QString, QString> m_memIndex;
};
