#pragma once

#include <QJsonArray>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariantList>

struct MediaSegment {
    QString type; // "Intro" | "Outro" | "Recap" | "Preview" | "Commercial"
    double startSeconds = 0.0;
    double endSeconds = 0.0;
    bool fromChapterFallback = false;
};

class SegmentMatcher : public QObject
{
    Q_OBJECT
public:
    explicit SegmentMatcher(QObject *parent = nullptr);

    static QList<MediaSegment> buildSegments(const QJsonArray &mediaSegmentsJson,
                                             const QVariantList &chapters,
                                             double durationSeconds,
                                             const QString &introRegexPattern,
                                             const QString &outroRegexPattern);

    static MediaSegment activeSegmentAt(const QList<MediaSegment> &segments, double positionSeconds);
};
