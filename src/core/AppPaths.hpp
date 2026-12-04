#pragma once

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QString>

namespace AppPaths {

/// Returns `<exeDir>/portable` when running in portable mode (when a `portable/` directory
/// or `portable.txt` marker sits next to the executable and is writable), or empty otherwise.
inline QString portableDataDir()
{
    if (!QCoreApplication::instance()) {
        return {};
    }
    const QString exeDir = QCoreApplication::applicationDirPath();
    if (exeDir.isEmpty()) {
        return {};
    }
    const QString portableDir = exeDir + QStringLiteral("/portable");
    const QString markerFile = exeDir + QStringLiteral("/portable.txt");

    if (QDir(portableDir).exists()) {
        if (QFileInfo(portableDir).isWritable()) {
            return portableDir;
        }
        return {};
    }
    if (QFileInfo::exists(markerFile) && QDir().mkpath(portableDir)) {
        if (QFileInfo(portableDir).isWritable()) {
            return portableDir;
        }
    }
    return {};
}

inline QString configDir()
{
    const QString portable = portableDataDir();
    if (!portable.isEmpty()) {
        return portable;
    }
    return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
           + QStringLiteral("/jellyfin-tv");
}

inline QString cacheDir()
{
    const QString portable = portableDataDir();
    if (!portable.isEmpty()) {
        return portable + QStringLiteral("/cache/images");
    }
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
           + QStringLiteral("/jellyfin-tv/images");
}

inline QString subtitleTempDir()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    if (base.isEmpty()) {
        base = QDir::tempPath();
    }
    return base + QStringLiteral("/jellyfin-tv-subs");
}

} // namespace AppPaths
