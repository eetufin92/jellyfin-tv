#include "PresetManager.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QVariantMap>

PresetManager::PresetManager(const QString &filePath, QObject *parent)
    : QObject(parent)
    , m_filePath(filePath)
{
    if (m_filePath.isEmpty()) {
        m_filePath = QStandardPaths::writableLocation(QStandardPaths::ConfigLocation)
                     + QStringLiteral("/jellyfin-tv/presets.json");
    }
    load();
}

void PresetManager::ensureBuiltinPresets()
{
    if (!m_presets.isEmpty()) {
        return;
    }
    m_presets.append(StreamPreset{
        QStringLiteral("jpn-eng"),
        QStringLiteral("JPN Audio + ENG Subs"),
        {QStringLiteral("jpn"), QStringLiteral("ja"), QStringLiteral("jp")},
        QStringLiteral("full"),
        {QStringLiteral("eng"), QStringLiteral("en")},
        true,
        true,
        QStringLiteral("anime4k-fast"),
    });
    m_presets.append(StreamPreset{
        QStringLiteral("eng-none"),
        QStringLiteral("ENG Audio + Forced Subs"),
        {QStringLiteral("eng"), QStringLiteral("en")},
        QStringLiteral("forced"),
        {QStringLiteral("eng"), QStringLiteral("en")},
        false,
        false,
        QStringLiteral("off"),
    });
    m_presets.append(StreamPreset{
        QStringLiteral("orig-eng"),
        QStringLiteral("Default Audio + ENG Subs"),
        {},
        QStringLiteral("full"),
        {QStringLiteral("eng"), QStringLiteral("en")},
        true,
        true,
        QStringLiteral("off"),
    });
}

QVariantList PresetManager::presetsVariant() const
{
    QVariantList out;
    for (const StreamPreset &p : m_presets) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), p.id);
        m.insert(QStringLiteral("name"), p.name);
        m.insert(QStringLiteral("audioLangs"), p.audioLangs.join(QStringLiteral(", ")));
        m.insert(QStringLiteral("subtitleMode"), p.subtitleMode);
        m.insert(QStringLiteral("subtitleLangs"), p.subtitleLangs.join(QStringLiteral(", ")));
        m.insert(QStringLiteral("preferAssOverSrt"), p.preferAssOverSrt);
        m.insert(QStringLiteral("avoidSignsSongs"), p.avoidSignsSongs);
        m.insert(QStringLiteral("shaderProfile"), p.shaderProfile);
        out.append(m);
    }
    return out;
}

void PresetManager::setGlobalDefaultId(const QString &presetId)
{
    if (m_globalDefaultId == presetId) return;
    m_globalDefaultId = presetId;
    save();
    Q_EMIT presetsChanged();
}

QString PresetManager::effectivePresetId(const QString &seriesId, const QString &libraryId) const
{
    if (!seriesId.isEmpty() && m_seriesOverrides.contains(seriesId)) {
        const QString id = m_seriesOverrides.value(seriesId);
        if (!id.isEmpty()) return id;
    }
    if (!libraryId.isEmpty() && m_libraryDefaults.contains(libraryId)) {
        const QString id = m_libraryDefaults.value(libraryId);
        if (!id.isEmpty()) return id;
    }
    return m_globalDefaultId;
}

QString PresetManager::seriesOverride(const QString &seriesId) const
{
    return m_seriesOverrides.value(seriesId);
}

void PresetManager::setSeriesOverride(const QString &seriesId, const QString &presetId)
{
    if (seriesId.isEmpty()) return;
    if (presetId.isEmpty()) {
        m_seriesOverrides.remove(seriesId);
    } else {
        m_seriesOverrides.insert(seriesId, presetId);
    }
    save();
    Q_EMIT presetsChanged();
}

QString PresetManager::libraryDefault(const QString &libraryId) const
{
    return m_libraryDefaults.value(libraryId);
}

void PresetManager::setLibraryDefault(const QString &libraryId, const QString &presetId)
{
    if (libraryId.isEmpty()) return;
    if (presetId.isEmpty()) {
        m_libraryDefaults.remove(libraryId);
    } else {
        m_libraryDefaults.insert(libraryId, presetId);
    }
    save();
    Q_EMIT presetsChanged();
}

static QStringList splitCsv(const QString &csv)
{
    QStringList out;
    for (const QString &part : csv.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const QString trimmed = part.trimmed().toLower();
        if (!trimmed.isEmpty()) {
            out.append(trimmed);
        }
    }
    return out;
}

void PresetManager::savePreset(const QString &id,
                               const QString &name,
                               const QString &audioLangsCsv,
                               const QString &subtitleMode,
                               const QString &subtitleLangsCsv,
                               bool preferAssOverSrt,
                               bool avoidSignsSongs,
                               const QString &shaderProfile)
{
    const QString cleanId = id.trimmed().isEmpty()
                                ? QStringLiteral("preset-") + QString::number(m_presets.size() + 1)
                                : id.trimmed();
    StreamPreset p{
        cleanId,
        name.trimmed().isEmpty() ? cleanId : name.trimmed(),
        splitCsv(audioLangsCsv),
        subtitleMode,
        splitCsv(subtitleLangsCsv),
        preferAssOverSrt,
        avoidSignsSongs,
        shaderProfile,
    };

    bool updated = false;
    for (StreamPreset &existing : m_presets) {
        if (existing.id == cleanId) {
            existing = p;
            updated = true;
            break;
        }
    }
    if (!updated) {
        m_presets.append(p);
    }
    save();
    Q_EMIT presetsChanged();
}

void PresetManager::deletePreset(const QString &id)
{
    if (m_presets.size() <= 1) return;
    for (int i = 0; i < m_presets.size(); ++i) {
        if (m_presets.at(i).id == id) {
            m_presets.removeAt(i);
            break;
        }
    }
    if (m_globalDefaultId == id && !m_presets.isEmpty()) {
        m_globalDefaultId = m_presets.first().id;
    }
    save();
    Q_EMIT presetsChanged();
}

QString PresetManager::presetName(const QString &id) const
{
    for (const StreamPreset &p : m_presets) {
        if (p.id == id) return p.name;
    }
    return id;
}

QString PresetManager::presetShaderProfile(const QString &id) const
{
    for (const StreamPreset &p : m_presets) {
        if (p.id == id) return p.shaderProfile;
    }
    return QStringLiteral("off");
}

StreamPreset PresetManager::getPreset(const QString &id) const
{
    for (const StreamPreset &p : m_presets) {
        if (p.id == id) return p;
    }
    return m_presets.isEmpty() ? StreamPreset{} : m_presets.first();
}

QStringList PresetManager::normalizeLangCodes(const QString &lang)
{
    const QString l = lang.trimmed().toLower();
    if (l.isEmpty()) return {};
    if (l == QStringLiteral("jpn") || l == QStringLiteral("ja") || l == QStringLiteral("jp") || l == QStringLiteral("japanese")) {
        return {QStringLiteral("jpn"), QStringLiteral("ja"), QStringLiteral("jp")};
    }
    if (l == QStringLiteral("eng") || l == QStringLiteral("en") || l == QStringLiteral("english")) {
        return {QStringLiteral("eng"), QStringLiteral("en")};
    }
    if (l == QStringLiteral("fin") || l == QStringLiteral("fi") || l == QStringLiteral("finnish")) {
        return {QStringLiteral("fin"), QStringLiteral("fi")};
    }
    return {l};
}

static bool langMatches(const QString &streamLang, const QStringList &wanted)
{
    if (wanted.isEmpty()) return false;
    const QStringList streamForms = PresetManager::normalizeLangCodes(streamLang);
    for (const QString &w : wanted) {
        const QStringList wantedForms = PresetManager::normalizeLangCodes(w);
        for (const QString &sf : streamForms) {
            if (wantedForms.contains(sf)) {
                return true;
            }
        }
    }
    return false;
}

static int langPriority(const QString &streamLang, const QStringList &wanted)
{
    const QStringList streamForms = PresetManager::normalizeLangCodes(streamLang);
    for (int idx = 0; idx < wanted.size(); ++idx) {
        const QStringList wantedForms = PresetManager::normalizeLangCodes(wanted.at(idx));
        for (const QString &sf : streamForms) {
            if (wantedForms.contains(sf)) {
                return idx;
            }
        }
    }
    return 999;
}

ResolvedTracks PresetManager::resolveTracks(const QJsonObject &mediaSource, const QString &presetId) const
{
    const StreamPreset preset = getPreset(presetId);
    ResolvedTracks res;
    res.appliedPresetId = preset.id;
    res.shaderProfile = preset.shaderProfile;

    const QJsonArray streams = mediaSource.value(QStringLiteral("MediaStreams")).toArray();

    // Build 1-based mpv ordinals for embedded Audio and Subtitle tracks
    struct Candidate {
        int jellyfinIndex = -1;
        int mpvOrdinal = 0;
        bool isExternal = false;
        bool isDefault = false;
        bool isForced = false;
        int channels = 0;
        QString lang;
        QString title;
        QString codec;
        QString deliveryUrl;
    };

    QList<Candidate> audioTracks;
    QList<Candidate> subTracks;
    int audioOrdinal = 0;
    int subOrdinal = 0;

    for (const QJsonValue &sv : streams) {
        const QJsonObject s = sv.toObject();
        const QString type = s.value(QStringLiteral("Type")).toString();
        const bool isExternal = s.value(QStringLiteral("IsExternal")).toBool(false);

        Candidate c;
        c.jellyfinIndex = s.value(QStringLiteral("Index")).toInt(-1);
        c.isExternal = isExternal;
        c.isDefault = s.value(QStringLiteral("IsDefault")).toBool(false);
        c.isForced = s.value(QStringLiteral("IsForced")).toBool(false);
        c.channels = s.value(QStringLiteral("Channels")).toInt(0);
        c.lang = s.value(QStringLiteral("Language")).toString().toLower();
        c.title = s.value(QStringLiteral("Title")).toString();
        if (c.title.isEmpty()) {
            c.title = s.value(QStringLiteral("DisplayTitle")).toString();
        }
        c.codec = s.value(QStringLiteral("Codec")).toString().toLower();
        c.deliveryUrl = s.value(QStringLiteral("DeliveryUrl")).toString();

        if (type == QStringLiteral("Audio")) {
            if (!isExternal) {
                c.mpvOrdinal = ++audioOrdinal;
            }
            audioTracks.append(c);
        } else if (type == QStringLiteral("Subtitle")) {
            if (!isExternal) {
                c.mpvOrdinal = ++subOrdinal;
            }
            subTracks.append(c);
        }
    }

    // 1. Resolve Audio
    int bestAudioScore = -100000;
    for (const Candidate &a : audioTracks) {
        if (a.isExternal || a.mpvOrdinal <= 0) continue;
        int score = 0;
        if (!preset.audioLangs.isEmpty() && langMatches(a.lang, preset.audioLangs)) {
            score += 10000 - langPriority(a.lang, preset.audioLangs) * 100;
        } else if (preset.audioLangs.isEmpty() && a.isDefault) {
            score += 500;
        }
        if (a.isDefault) score += 50;
        score += qMin(a.channels, 8) * 5;
        if (a.title.contains(QStringLiteral("commentary"), Qt::CaseInsensitive)) {
            score -= 500;
        }

        if (score > bestAudioScore) {
            bestAudioScore = score;
            res.jellyfinAudioIndex = a.jellyfinIndex;
            res.mpvAid = a.mpvOrdinal;
        }
    }

    // 2. Resolve Subtitle
    if (preset.subtitleMode == QStringLiteral("off")) {
        res.mpvSid = 0;
        return res;
    }

    static const QRegularExpression signsRe(QStringLiteral(R"(\b(signs?|songs?|signs\s*&\s*songs|forced)\b)"),
                                            QRegularExpression::CaseInsensitiveOption);

    int bestSubScore = -100000;
    const Candidate *bestSub = nullptr;
    for (const Candidate &sub : subTracks) {
        if (preset.subtitleMode == QStringLiteral("forced") && !sub.isForced) {
            continue;
        }
        if (!preset.subtitleLangs.isEmpty() && !langMatches(sub.lang, preset.subtitleLangs)) {
            continue;
        }

        int score = 0;
        if (!preset.subtitleLangs.isEmpty()) {
            score += 10000 - langPriority(sub.lang, preset.subtitleLangs) * 100;
        }

        const bool looksSigns = signsRe.match(sub.title).hasMatch();
        if (preset.subtitleMode == QStringLiteral("full")) {
            if (preset.avoidSignsSongs && (looksSigns || sub.isForced)) {
                score -= 2000;
            }
            if (!looksSigns && !sub.isForced) {
                score += 500;
            }
        } else if (preset.subtitleMode == QStringLiteral("forced")) {
            if (sub.isForced) score += 1000;
        }

        if (preset.preferAssOverSrt) {
            if (sub.codec == QStringLiteral("ass") || sub.codec == QStringLiteral("ssa")) {
                score += 200;
            } else if (sub.codec == QStringLiteral("subrip") || sub.codec == QStringLiteral("srt")) {
                score += 100;
            }
        }
        if (sub.isDefault) score += 40;
        if (sub.isExternal) score += 10; // Sidecar subs are often curated

        if (score > bestSubScore) {
            bestSubScore = score;
            bestSub = &sub;
        }
    }

    if (bestSub) {
        res.jellyfinSubtitleIndex = bestSub->jellyfinIndex;
        res.subtitleIsExternal = bestSub->isExternal;
        res.subtitleCodec = bestSub->codec;
        res.subtitleDeliveryUrl = bestSub->deliveryUrl;
        res.subtitleTitle = bestSub->title;
        res.subtitleLang = bestSub->lang;
        res.mpvSid = bestSub->isExternal ? 0 : bestSub->mpvOrdinal;
    }

    return res;
}

bool PresetManager::load()
{
    QFile file(m_filePath);
    if (!file.exists()) {
        ensureBuiltinPresets();
        return save();
    }
    if (!file.open(QIODevice::ReadOnly)) {
        ensureBuiltinPresets();
        return false;
    }

    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    m_presets.clear();
    const QJsonArray arr = root.value(QStringLiteral("presets")).toArray();
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        StreamPreset p;
        p.id = o.value(QStringLiteral("id")).toString();
        p.name = o.value(QStringLiteral("name")).toString();
        for (const QJsonValue &al : o.value(QStringLiteral("audioLangs")).toArray()) {
            p.audioLangs.append(al.toString().toLower());
        }
        p.subtitleMode = o.value(QStringLiteral("subtitleMode")).toString(QStringLiteral("full"));
        for (const QJsonValue &sl : o.value(QStringLiteral("subtitleLangs")).toArray()) {
            p.subtitleLangs.append(sl.toString().toLower());
        }
        p.preferAssOverSrt = o.value(QStringLiteral("preferAssOverSrt")).toBool(true);
        p.avoidSignsSongs = o.value(QStringLiteral("avoidSignsSongs")).toBool(true);
        p.shaderProfile = o.value(QStringLiteral("shaderProfile")).toString(QStringLiteral("off"));
        if (!p.id.isEmpty()) {
            m_presets.append(p);
        }
    }
    ensureBuiltinPresets();

    m_globalDefaultId = root.value(QStringLiteral("globalDefaultId")).toString(QStringLiteral("jpn-eng"));

    m_libraryDefaults.clear();
    const QJsonObject libObj = root.value(QStringLiteral("libraryDefaults")).toObject();
    for (auto it = libObj.begin(); it != libObj.end(); ++it) {
        m_libraryDefaults.insert(it.key(), it.value().toString());
    }

    m_seriesOverrides.clear();
    const QJsonObject serObj = root.value(QStringLiteral("seriesOverrides")).toObject();
    for (auto it = serObj.begin(); it != serObj.end(); ++it) {
        m_seriesOverrides.insert(it.key(), it.value().toString());
    }
    return true;
}

bool PresetManager::save() const
{
    const QFileInfo fi(m_filePath);
    QDir().mkpath(fi.absolutePath());

    QJsonArray arr;
    for (const StreamPreset &p : m_presets) {
        QJsonObject o;
        o.insert(QStringLiteral("id"), p.id);
        o.insert(QStringLiteral("name"), p.name);
        QJsonArray al;
        for (const QString &s : p.audioLangs) al.append(s);
        o.insert(QStringLiteral("audioLangs"), al);
        o.insert(QStringLiteral("subtitleMode"), p.subtitleMode);
        QJsonArray sl;
        for (const QString &s : p.subtitleLangs) sl.append(s);
        o.insert(QStringLiteral("subtitleLangs"), sl);
        o.insert(QStringLiteral("preferAssOverSrt"), p.preferAssOverSrt);
        o.insert(QStringLiteral("avoidSignsSongs"), p.avoidSignsSongs);
        o.insert(QStringLiteral("shaderProfile"), p.shaderProfile);
        arr.append(o);
    }

    QJsonObject libObj;
    for (auto it = m_libraryDefaults.begin(); it != m_libraryDefaults.end(); ++it) {
        libObj.insert(it.key(), it.value());
    }
    QJsonObject serObj;
    for (auto it = m_seriesOverrides.begin(); it != m_seriesOverrides.end(); ++it) {
        serObj.insert(it.key(), it.value());
    }

    QJsonObject root;
    root.insert(QStringLiteral("globalDefaultId"), m_globalDefaultId);
    root.insert(QStringLiteral("presets"), arr);
    root.insert(QStringLiteral("libraryDefaults"), libObj);
    root.insert(QStringLiteral("seriesOverrides"), serObj);

    QFile file(m_filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}
