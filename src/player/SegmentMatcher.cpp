#include "SegmentMatcher.hpp"

#include <QJsonObject>
#include <QRegularExpression>
#include <QVariantMap>

#include <algorithm>

SegmentMatcher::SegmentMatcher(QObject *parent)
    : QObject(parent)
{
}

QList<MediaSegment> SegmentMatcher::buildSegments(const QJsonArray &mediaSegmentsJson,
                                                 const QVariantList &chapters,
                                                 double durationSeconds,
                                                 const QString &introRegexPattern,
                                                 const QString &outroRegexPattern)
{
    QList<MediaSegment> segments;
    bool hasIntro = false;
    bool hasOutro = false;

    for (const QJsonValue &val : mediaSegmentsJson) {
        const QJsonObject obj = val.toObject();
        const QString type = obj.value(QStringLiteral("Type")).toString();
        const qint64 startTicks = obj.value(QStringLiteral("StartTicks")).toVariant().toLongLong();
        const qint64 endTicks = obj.value(QStringLiteral("EndTicks")).toVariant().toLongLong();
        const double startSec = static_cast<double>(startTicks) / 10000000.0;
        const double endSec = static_cast<double>(endTicks) / 10000000.0;
        if (type.isEmpty() || endSec <= startSec) {
            continue;
        }
        if (type.compare(QStringLiteral("Intro"), Qt::CaseInsensitive) == 0) hasIntro = true;
        if (type.compare(QStringLiteral("Outro"), Qt::CaseInsensitive) == 0) hasOutro = true;
        segments.append(MediaSegment{type, startSec, endSec, false});
    }

    // Fallback to .chapters.txt / embedded chapters when server MediaSegments lack Intro/Outro
    if (!chapters.isEmpty() && (!hasIntro || !hasOutro)) {
        const QRegularExpression introRe(introRegexPattern, QRegularExpression::CaseInsensitiveOption);
        const QRegularExpression outroRe(outroRegexPattern, QRegularExpression::CaseInsensitiveOption);

        for (int i = 0; i < chapters.size(); ++i) {
            const QVariantMap ch = chapters.at(i).toMap();
            const QString name = ch.value(QStringLiteral("name")).toString().trimmed();
            if (name.isEmpty()) continue;

            const double startSec = ch.value(QStringLiteral("startSeconds")).toDouble();
            double endSec = durationSeconds > startSec ? durationSeconds : (startSec + 90.0);
            if (i + 1 < chapters.size()) {
                endSec = chapters.at(i + 1).toMap().value(QStringLiteral("startSeconds")).toDouble();
            }
            if (endSec <= startSec) continue;

            if (!hasIntro && introRe.isValid() && introRe.match(name).hasMatch()) {
                segments.append(MediaSegment{QStringLiteral("Intro"), startSec, endSec, true});
                hasIntro = true;
            } else if (!hasOutro && outroRe.isValid() && outroRe.match(name).hasMatch()) {
                segments.append(MediaSegment{QStringLiteral("Outro"), startSec, endSec, true});
                hasOutro = true;
            }
        }
    }

    std::sort(segments.begin(), segments.end(), [](const MediaSegment &a, const MediaSegment &b) {
        return a.startSeconds < b.startSeconds;
    });
    return segments;
}

MediaSegment SegmentMatcher::activeSegmentAt(const QList<MediaSegment> &segments, double positionSeconds)
{
    for (const MediaSegment &seg : segments) {
        if (positionSeconds >= seg.startSeconds && positionSeconds < (seg.endSeconds - 0.5)) {
            return seg;
        }
    }
    return {};
}
