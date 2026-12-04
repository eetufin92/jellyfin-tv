#pragma once
#include <QObject>

class TestPresets : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void resolvesJapaneseAudioAndFullEnglishAssOverSigns();
    void resolvesExternalSubtitleAndMapsMpvOrdinals();
    void seriesOverrideBeatsLibraryAndGlobalDefaults();
};
