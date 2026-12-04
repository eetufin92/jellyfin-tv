#include "test_presets.hpp"
#include "player/PresetManager.hpp"

#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

void TestPresets::resolvesJapaneseAudioAndFullEnglishAssOverSigns()
{
    QTemporaryDir tmp;
    PresetManager pm(tmp.filePath(QStringLiteral("presets.json")));

    QJsonArray streams;
    streams.append(QJsonObject{{QStringLiteral("Index"), 0}, {QStringLiteral("Type"), QStringLiteral("Video")}});
    streams.append(QJsonObject{{QStringLiteral("Index"), 1}, {QStringLiteral("Type"), QStringLiteral("Audio")}, {QStringLiteral("Language"), QStringLiteral("eng")}, {QStringLiteral("IsDefault"), true}, {QStringLiteral("Channels"), 2}});
    streams.append(QJsonObject{{QStringLiteral("Index"), 2}, {QStringLiteral("Type"), QStringLiteral("Audio")}, {QStringLiteral("Language"), QStringLiteral("jpn")}, {QStringLiteral("IsDefault"), false}, {QStringLiteral("Channels"), 2}});
    streams.append(QJsonObject{{QStringLiteral("Index"), 3}, {QStringLiteral("Type"), QStringLiteral("Subtitle")}, {QStringLiteral("Language"), QStringLiteral("eng")}, {QStringLiteral("Title"), QStringLiteral("Signs & Songs")}, {QStringLiteral("Codec"), QStringLiteral("ass")}, {QStringLiteral("IsForced"), true}});
    streams.append(QJsonObject{{QStringLiteral("Index"), 4}, {QStringLiteral("Type"), QStringLiteral("Subtitle")}, {QStringLiteral("Language"), QStringLiteral("eng")}, {QStringLiteral("Title"), QStringLiteral("Full Subtitles")}, {QStringLiteral("Codec"), QStringLiteral("ass")}, {QStringLiteral("IsDefault"), false}});

    const QJsonObject source{{QStringLiteral("MediaStreams"), streams}};
    const ResolvedTracks r = pm.resolveTracks(source, QStringLiteral("jpn-eng"));

    // Jellyfin index 2 is 2nd audio stream => mpv aid=2; Jellyfin index 4 is 2nd sub stream => mpv sid=2
    QCOMPARE(r.jellyfinAudioIndex, 2);
    QCOMPARE(r.mpvAid, 2);
    QCOMPARE(r.jellyfinSubtitleIndex, 4);
    QCOMPARE(r.mpvSid, 2);
    QCOMPARE(r.subtitleIsExternal, false);
    QCOMPARE(r.shaderProfile, QStringLiteral("anime4k-fast"));
}

void TestPresets::resolvesExternalSubtitleAndMapsMpvOrdinals()
{
    QTemporaryDir tmp;
    PresetManager pm(tmp.filePath(QStringLiteral("presets.json")));

    QJsonArray streams;
    streams.append(QJsonObject{{QStringLiteral("Index"), 0}, {QStringLiteral("Type"), QStringLiteral("Video")}});
    streams.append(QJsonObject{{QStringLiteral("Index"), 1}, {QStringLiteral("Type"), QStringLiteral("Audio")}, {QStringLiteral("Language"), QStringLiteral("ja")}});
    streams.append(QJsonObject{
        {QStringLiteral("Index"), 2},
        {QStringLiteral("Type"), QStringLiteral("Subtitle")},
        {QStringLiteral("Language"), QStringLiteral("en")},
        {QStringLiteral("Codec"), QStringLiteral("ass")},
        {QStringLiteral("IsExternal"), true},
        {QStringLiteral("DeliveryUrl"), QStringLiteral("/Videos/1/1/Subtitles/2/Stream.ass")}
    });

    const QJsonObject source{{QStringLiteral("MediaStreams"), streams}};
    const ResolvedTracks r = pm.resolveTracks(source, QStringLiteral("jpn-eng"));

    QCOMPARE(r.mpvAid, 1);
    QCOMPARE(r.subtitleIsExternal, true);
    QCOMPARE(r.mpvSid, 0);
    QCOMPARE(r.jellyfinSubtitleIndex, 2);
    QCOMPARE(r.subtitleCodec, QStringLiteral("ass"));
}

void TestPresets::seriesOverrideBeatsLibraryAndGlobalDefaults()
{
    QTemporaryDir tmp;
    PresetManager pm(tmp.filePath(QStringLiteral("presets.json")));
    pm.setGlobalDefaultId(QStringLiteral("eng-none"));
    pm.setLibraryDefault(QStringLiteral("lib-anime"), QStringLiteral("orig-eng"));
    pm.setSeriesOverride(QStringLiteral("series-1"), QStringLiteral("jpn-eng"));

    QCOMPARE(pm.effectivePresetId(QStringLiteral("series-1"), QStringLiteral("lib-anime")), QStringLiteral("jpn-eng"));
    QCOMPARE(pm.effectivePresetId(QStringLiteral("series-2"), QStringLiteral("lib-anime")), QStringLiteral("orig-eng"));
    QCOMPARE(pm.effectivePresetId(QStringLiteral("series-3"), QStringLiteral("lib-movies")), QStringLiteral("eng-none"));
}

QTEST_GUILESS_MAIN(TestPresets)
