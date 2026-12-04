#include "test_segments.hpp"
#include "player/SegmentMatcher.hpp"

#include <QVariantMap>
#include <QtTest>

void TestSegments::fallsBackToChapterTxtIntroAndOutro()
{
    QVariantList chapters;
    chapters.append(QVariantMap{{QStringLiteral("name"), QStringLiteral("Cold Open")}, {QStringLiteral("startSeconds"), 0.0}});
    chapters.append(QVariantMap{{QStringLiteral("name"), QStringLiteral("OP")}, {QStringLiteral("startSeconds"), 85.0}});
    chapters.append(QVariantMap{{QStringLiteral("name"), QStringLiteral("Episode")}, {QStringLiteral("startSeconds"), 175.0}});
    chapters.append(QVariantMap{{QStringLiteral("name"), QStringLiteral("ED")}, {QStringLiteral("startSeconds"), 1320.0}});

    const auto segs = SegmentMatcher::buildSegments(
        QJsonArray(),
        chapters,
        1420.0,
        QStringLiteral(R"(^(intro|opening|op)\b)"),
        QStringLiteral(R"(^(outro|ending|ed|credits)\b)"));

    QCOMPARE(segs.size(), 2);
    QCOMPARE(segs.at(0).type, QStringLiteral("Intro"));
    QCOMPARE(segs.at(0).startSeconds, 85.0);
    QCOMPARE(segs.at(0).endSeconds, 175.0);
    QCOMPARE(segs.at(1).type, QStringLiteral("Outro"));
    QCOMPARE(segs.at(1).startSeconds, 1320.0);
    QCOMPARE(segs.at(1).endSeconds, 1420.0);

    const auto activeIntro = SegmentMatcher::activeSegmentAt(segs, 100.0);
    QCOMPARE(activeIntro.type, QStringLiteral("Intro"));
}

void TestSegments::prefersServerMediaSegmentsOverChapterFallback()
{
    QJsonArray serverSegs;
    serverSegs.append(QJsonObject{
        {QStringLiteral("Type"), QStringLiteral("Intro")},
        {QStringLiteral("StartTicks"), 90LL * 10000000LL},
        {QStringLiteral("EndTicks"), 180LL * 10000000LL},
    });

    QVariantList chapters;
    chapters.append(QVariantMap{{QStringLiteral("name"), QStringLiteral("Opening")}, {QStringLiteral("startSeconds"), 85.0}});
    chapters.append(QVariantMap{{QStringLiteral("name"), QStringLiteral("Part A")}, {QStringLiteral("startSeconds"), 175.0}});

    const auto segs = SegmentMatcher::buildSegments(
        serverSegs,
        chapters,
        1420.0,
        QStringLiteral(R"(^(intro|opening|op)\b)"),
        QStringLiteral(R"(^(outro|ending|ed|credits)\b)"));

    QCOMPARE(segs.size(), 1);
    QCOMPARE(segs.at(0).startSeconds, 90.0);
    QCOMPARE(segs.at(0).fromChapterFallback, false);
}

QTEST_GUILESS_MAIN(TestSegments)
