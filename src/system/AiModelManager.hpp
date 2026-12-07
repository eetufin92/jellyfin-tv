#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

class AppConfig;

/// Scans bundled/custom ONNX model folders on Windows x64 and exposes available
/// frame-generation (RIFE / distilDRBA) and upscaling/restoration (AnimeJaNai / UAI) models to QML.
class AiModelManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(bool runtimeAvailable READ runtimeAvailable NOTIFY modelsChanged)
    Q_PROPERTY(QString defaultModelsDir READ defaultModelsDir CONSTANT)
    Q_PROPERTY(QString customModelsDir READ customModelsDir WRITE setCustomModelsDir NOTIFY modelsChanged)
    Q_PROPERTY(QString activeModelsSummary READ activeModelsSummary NOTIFY modelsChanged)
    Q_PROPERTY(QVariantList frameGenModels READ frameGenModels NOTIFY modelsChanged)
    Q_PROPERTY(QVariantList upscaleModels READ upscaleModels NOTIFY modelsChanged)

public:
    explicit AiModelManager(AppConfig *config, QObject *parent = nullptr);

    bool supported() const;
    bool runtimeAvailable() const { return m_runtimeAvailable; }
    QString defaultModelsDir() const { return m_defaultModelsDir; }
    QString customModelsDir() const;
    void setCustomModelsDir(const QString &dir);
    QString activeModelsSummary() const;
    QVariantList frameGenModels() const { return m_frameGenModels; }
    QVariantList upscaleModels() const { return m_upscaleModels; }

    Q_INVOKABLE void rescan();
    Q_INVOKABLE void clearCustomDir();
    Q_INVOKABLE QString labelForPath(const QString &path) const;

Q_SIGNALS:
    void modelsChanged();

private:
    void scanDirectory(const QString &rootDir, int depth, QVariantList &fgOut, QVariantList &upOut);

    AppConfig *m_config = nullptr;
    QString m_defaultModelsDir;
    bool m_runtimeAvailable = false;
    QVariantList m_frameGenModels;
    QVariantList m_upscaleModels;
};
