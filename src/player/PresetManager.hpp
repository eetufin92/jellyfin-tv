#pragma once

#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>

struct StreamPreset {
    QString id;
    QString name;
    QStringList audioLangs;
    QString subtitleMode = QStringLiteral("full"); // "full" | "forced" | "off"
    QStringList subtitleLangs;
    bool preferAssOverSrt = true;
    bool avoidSignsSongs = true;
    QString shaderProfile = QStringLiteral("off"); // "off" | "anime4k-fast" | "anime4k-hq"
};

struct ResolvedTracks {
    int jellyfinAudioIndex = -1;
    int mpvAid = 0; // 1-based embedded audio ordinal, 0 = auto
    int jellyfinSubtitleIndex = -1;
    int mpvSid = 0; // 1-based embedded sub ordinal, 0 = none
    bool subtitleIsExternal = false;
    QString subtitleCodec;
    QString subtitleDeliveryUrl;
    QString subtitleTitle;
    QString subtitleLang;
    QString shaderProfile = QStringLiteral("off");
    QString appliedPresetId;
};

class PresetManager : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList presets READ presetsVariant NOTIFY presetsChanged)
    Q_PROPERTY(QString globalDefaultId READ globalDefaultId WRITE setGlobalDefaultId NOTIFY presetsChanged)

public:
    explicit PresetManager(const QString &filePath = QString(), QObject *parent = nullptr);

    QVariantList presetsVariant() const;
    QString globalDefaultId() const { return m_globalDefaultId; }
    void setGlobalDefaultId(const QString &presetId);

    Q_INVOKABLE QString effectivePresetId(const QString &seriesId, const QString &libraryId) const;
    Q_INVOKABLE QString seriesOverride(const QString &seriesId) const;
    Q_INVOKABLE void setSeriesOverride(const QString &seriesId, const QString &presetId);
    Q_INVOKABLE QString libraryDefault(const QString &libraryId) const;
    Q_INVOKABLE void setLibraryDefault(const QString &libraryId, const QString &presetId);

    Q_INVOKABLE void savePreset(const QString &id,
                                const QString &name,
                                const QString &audioLangsCsv,
                                const QString &subtitleMode,
                                const QString &subtitleLangsCsv,
                                bool preferAssOverSrt,
                                bool avoidSignsSongs,
                                const QString &shaderProfile);
    Q_INVOKABLE void deletePreset(const QString &id);

    Q_INVOKABLE QString presetName(const QString &id) const;
    Q_INVOKABLE QString presetShaderProfile(const QString &id) const;

    StreamPreset getPreset(const QString &id) const;
    ResolvedTracks resolveTracks(const QJsonObject &mediaSource, const QString &presetId) const;

    static QStringList normalizeLangCodes(const QString &lang);

    bool load();
    bool save() const;

Q_SIGNALS:
    void presetsChanged();

private:
    void ensureBuiltinPresets();

    QString m_filePath;
    QList<StreamPreset> m_presets;
    QString m_globalDefaultId = QStringLiteral("jpn-eng");
    QMap<QString, QString> m_libraryDefaults;
    QMap<QString, QString> m_seriesOverrides;
};
