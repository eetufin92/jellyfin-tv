#include "AiModelManager.hpp"
#include "../core/AppConfig.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QUrl>
#include <QVariantMap>

#ifdef JELLYFIN_TV_HAS_ONNXRUNTIME
#include "../player/OnnxDirectMlEngine.hpp"
#endif

AiModelManager::AiModelManager(AppConfig *config, QObject *parent)
    : QObject(parent)
    , m_config(config)
{
    m_defaultModelsDir = QCoreApplication::applicationDirPath() + QStringLiteral("/models");
    if (m_config) {
        connect(m_config, &AppConfig::configChanged, this, &AiModelManager::rescan);
    }
    rescan();
}

bool AiModelManager::supported() const
{
#ifdef JELLYFIN_TV_HAS_ONNXRUNTIME
    return true;
#else
    return false;
#endif
}

QString AiModelManager::customModelsDir() const
{
    return m_config ? m_config->aiModelsDir() : QString();
}

void AiModelManager::setCustomModelsDir(const QString &dir)
{
    if (!m_config) return;
    QString cleaned = dir.trimmed();
    if (cleaned.startsWith(QStringLiteral("file:"))) {
        cleaned = QUrl(cleaned).toLocalFile();
    }
    cleaned = QDir::toNativeSeparators(cleaned);
    m_config->setAiModelsDir(cleaned);
}

void AiModelManager::clearCustomDir()
{
    if (m_config) {
        m_config->setAiModelsDir(QString());
    }
}

QString AiModelManager::activeModelsSummary() const
{
    if (!supported()) {
        return QStringLiteral("Windows x64 only");
    }
    if (!m_runtimeAvailable) {
        return QStringLiteral("onnxruntime.dll / DirectML.dll missing");
    }
    const QString custom = customModelsDir();
    const QString dirHint = custom.isEmpty() ? m_defaultModelsDir : custom;
    return QStringLiteral("%1 (%2 FG, %3 Upscalers)")
        .arg(dirHint)
        .arg(m_frameGenModels.size())
        .arg(m_upscaleModels.size());
}

QString AiModelManager::labelForPath(const QString &path) const
{
    if (path.isEmpty()) return QStringLiteral("Off");
    for (const QVariant &v : m_frameGenModels) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("path")).toString() == path) {
            return m.value(QStringLiteral("label")).toString();
        }
    }
    for (const QVariant &v : m_upscaleModels) {
        const QVariantMap m = v.toMap();
        if (m.value(QStringLiteral("path")).toString() == path) {
            return m.value(QStringLiteral("label")).toString();
        }
    }
    return QFileInfo(path).completeBaseName();
}

void AiModelManager::rescan()
{
#ifdef JELLYFIN_TV_HAS_ONNXRUNTIME
    m_runtimeAvailable = OnnxDirectMlEngine::isRuntimeAvailable();
#else
    m_runtimeAvailable = false;
#endif

    QVariantList fg;
    QVariantList up;
    QSet<QString> seenPaths;

    auto scanRoot = [&](const QString &root) {
        if (root.isEmpty()) return;
        QDir d(root);
        if (!d.exists()) return;
        QVariantList tmpFg;
        QVariantList tmpUp;
        scanDirectory(d.absolutePath(), 0, tmpFg, tmpUp);
        for (const QVariant &v : tmpFg) {
            const QString p = v.toMap().value(QStringLiteral("path")).toString();
            const QString key = QFileInfo(p).canonicalFilePath().toLower();
            if (!seenPaths.contains(key)) {
                seenPaths.insert(key);
                fg.append(v);
            }
        }
        for (const QVariant &v : tmpUp) {
            const QString p = v.toMap().value(QStringLiteral("path")).toString();
            const QString key = QFileInfo(p).canonicalFilePath().toLower();
            if (!seenPaths.contains(key)) {
                seenPaths.insert(key);
                up.append(v);
            }
        }
    };

    if (supported()) {
        QDir().mkpath(m_defaultModelsDir);
        scanRoot(customModelsDir());
        scanRoot(m_defaultModelsDir);
    }

    auto byLabel = [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("label")).toString().compare(
                   b.toMap().value(QStringLiteral("label")).toString(), Qt::CaseInsensitive) < 0;
    };
    std::sort(fg.begin(), fg.end(), byLabel);
    std::sort(up.begin(), up.end(), byLabel);

    m_frameGenModels = fg;
    m_upscaleModels = up;
    Q_EMIT modelsChanged();
}

void AiModelManager::scanDirectory(const QString &rootDir, int depth, QVariantList &fgOut, QVariantList &upOut)
{
    if (depth > 3) return;
    const QDir dir(rootDir);
    const QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &fi : entries) {
        if (fi.isDir()) {
            scanDirectory(fi.absoluteFilePath(), depth + 1, fgOut, upOut);
            continue;
        }
        if (fi.suffix().compare(QStringLiteral("onnx"), Qt::CaseInsensitive) != 0) {
            continue;
        }
        const QString absPath = QDir::toNativeSeparators(fi.absoluteFilePath());
        const QString base = fi.completeBaseName();
        const QString lowPath = absPath.toLower();
        const QString lowName = base.toLower();

        const bool isFrameGen = lowName.contains(QStringLiteral("rife"))
                                || lowName.contains(QStringLiteral("drba"))
                                || lowPath.contains(QStringLiteral("\\rife"))
                                || lowPath.contains(QStringLiteral("/rife"))
                                || lowPath.contains(QStringLiteral("\\drba"))
                                || lowPath.contains(QStringLiteral("/drba"));

        QVariantMap item;
        item.insert(QStringLiteral("path"), absPath);
        item.insert(QStringLiteral("label"), base);
        item.insert(QStringLiteral("isFp16"), lowName.contains(QStringLiteral("fp16")));

        if (isFrameGen) {
            const QString kind = lowName.contains(QStringLiteral("drba")) ? QStringLiteral("drba") : QStringLiteral("rife");
            item.insert(QStringLiteral("kind"), kind);
            fgOut.append(item);
        } else {
            int scaleHint = 2;
            if (lowName.contains(QStringLiteral("_x1")) || lowName.contains(QStringLiteral("1080fixer"))) {
                scaleHint = 1;
            } else if (lowName.contains(QStringLiteral("_x4"))) {
                scaleHint = 4;
            }
            item.insert(QStringLiteral("scaleHint"), scaleHint);
            upOut.append(item);
        }
    }
}
