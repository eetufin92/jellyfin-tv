#pragma once
#include <QObject>

class TestSegments : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void fallsBackToChapterTxtIntroAndOutro();
    void prefersServerMediaSegmentsOverChapterFallback();
};
