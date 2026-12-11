#include "test_display_mode.hpp"
#include "core/AppConfig.hpp"
#include "system/DisplayModeController.hpp"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

void TestDisplayMode::matchesCinemaModesAnd4kWhenShaderActive()
{
    QCOMPARE(DisplayModeController::chooseModeForMedia(QStringLiteral("cinema"), 23.976, 1080, false),
             QStringLiteral("1920x1080@23.976Hz"));
    QCOMPARE(DisplayModeController::chooseModeForMedia(QStringLiteral("cinema"), 23.976, 1080, true),
             QStringLiteral("3840x2160@23.976Hz"));
    QCOMPARE(DisplayModeController::chooseModeForMedia(QStringLiteral("cinema"), 24.0, 2160, false),
             QStringLiteral("3840x2160@24Hz"));
    QCOMPARE(DisplayModeController::chooseModeForMedia(QStringLiteral("cinema"), 50.0, 1080, true),
             QStringLiteral("1920x1080@50Hz"));
    QCOMPARE(DisplayModeController::chooseModeForMedia(QStringLiteral("cinema"), 59.94, 2160, false),
             QStringLiteral("3840x2160@59.94Hz"));
}

void TestDisplayMode::staysDesktopWhenPolicyOff()
{
    QCOMPARE(DisplayModeController::chooseModeForMedia(QStringLiteral("off"), 23.976, 2160, true),
             DisplayModeController::baseDesktopMode());
}

void TestDisplayMode::matchesRefreshOnlyAtDesktopResolution()
{
    const QList<OutputModeEntry> modes{
        {2560, 1440, 240.0, QStringLiteral("2560x1440@240Hz")},
        {2560, 1440, 59.94, QStringLiteral("2560x1440@59.94Hz")},
        {2560, 1440, 23.976, QStringLiteral("2560x1440@23.976Hz")},
        {1920, 1080, 23.976, QStringLiteral("1920x1080@23.976Hz")},
    };
    QCOMPARE(DisplayModeController::chooseModeForMedia(
                 QStringLiteral("refresh"), 23.976, 1080, false, modes, QStringLiteral("2560x1440@240Hz")),
             QStringLiteral("2560x1440@23.976Hz"));
    QCOMPARE(DisplayModeController::chooseModeForMedia(
                 QStringLiteral("cinema"), 23.976, 1080, false, modes, QStringLiteral("2560x1440@240Hz")),
             QStringLiteral("1920x1080@23.976Hz"));

    // Prefer 16:9 3840x2160 over DCI 4096x2160 and recover from stuck 4096x2160@24Hz on Sway
    const QList<OutputModeEntry> dciModes{
        {4096, 2160, 24.0, QStringLiteral("4096x2160@24Hz")},
        {3840, 2160, 24.0, QStringLiteral("3840x2160@24Hz")},
        {3840, 2160, 60.0, QStringLiteral("3840x2160@60Hz")},
        {3840, 2160, 120.0, QStringLiteral("3840x2160@120Hz")},
    };
    QCOMPARE(DisplayModeController::chooseModeForMedia(
                 QStringLiteral("cinema"), 24.0, 2160, false, dciModes, QStringLiteral("3840x2160@120Hz")),
             QStringLiteral("3840x2160@24Hz"));
    QCOMPARE(DisplayModeController::pickHealthyDesktopMode(
                 dciModes, 4096, 2160, 24.0, QStringLiteral("4096x2160@24Hz")),
             QStringLiteral("3840x2160@120Hz"));
}

void TestDisplayMode::customDisplayRulesPersistAndApply()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const QString cfgPath = tmpDir.filePath(QStringLiteral("config.json"));

    {
        AppConfig cfg(cfgPath);
        QCOMPARE(cfg.displayDefaultOutput(), QStringLiteral("DP-1"));
        QCOMPARE(cfg.displayFallbackMode(), QStringLiteral("2560x1440@119.998Hz"));
        QCOMPARE(cfg.displayIgnoredOutputs(), QStringList{QStringLiteral("HEADLESS")});
        QCOMPARE(cfg.displaySplitStateFile(), QStringLiteral("sway_split_state"));
        QCOMPARE(cfg.displayAvoidDci4k(), true);
        QCOMPARE(cfg.displayMinHealthyHz(), 49);
        QCOMPARE(cfg.displayMaxDesktopHz(), 125);
        QCOMPARE(cfg.displayCinema4kMinHeight(), 1440);
        QCOMPARE(cfg.displayCinemaHdMode(), QStringLiteral("1920x1080"));
        QCOMPARE(cfg.displayCinemaUhdMode(), QStringLiteral("3840x2160"));

        cfg.setDisplayDefaultOutput(QStringLiteral("HDMI-A-1"));
        cfg.setDisplayFallbackMode(QStringLiteral("3840x2160@60Hz"));
        cfg.setDisplayIgnoredOutputsText(QStringLiteral("HEADLESS, WL-"));
        cfg.setDisplaySplitStateFile(QStringLiteral("custom_split"));
        cfg.setDisplayAvoidDci4k(false);
        cfg.setDisplayMinHealthyHz(59);
        cfg.setDisplayMaxDesktopHz(60);
        cfg.setDisplayCinema4kMinHeight(1080);
        cfg.setDisplayCinemaHdMode(QStringLiteral("1280x720"));
        cfg.setDisplayCinemaUhdMode(QStringLiteral("2560x1440"));
        cfg.setDisplayDesktopModeForOutput(QStringLiteral("DP-1"), QStringLiteral("2560x1440@119.998Hz"));
    }

    QFile f(cfgPath);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    QVERIFY(root.contains(QStringLiteral("displayAvoidDci4k")));
    QVERIFY(root.contains(QStringLiteral("displayDesktopModes")));

    AppConfig reloaded(cfgPath);
    const DisplayModeRules rules = DisplayModeController::rulesFromConfig(&reloaded);
    QCOMPARE(rules.defaultOutput, QStringLiteral("HDMI-A-1"));
    QCOMPARE(rules.fallbackDesktopMode, QStringLiteral("3840x2160@60Hz"));
    QCOMPARE(rules.ignoredOutputPrefixes, QStringList({QStringLiteral("HEADLESS"), QStringLiteral("WL-")}));
    QCOMPARE(rules.splitStateFile, QStringLiteral("custom_split"));
    QCOMPARE(rules.avoidDci4k, false);
    QCOMPARE(rules.minHealthyHz, 59);
    QCOMPARE(rules.maxDesktopHz, 60);
    QCOMPARE(rules.cinema4kMinHeight, 1080);
    QCOMPARE(rules.cinemaHdMode, QStringLiteral("1280x720"));
    QCOMPARE(rules.cinemaUhdMode, QStringLiteral("2560x1440"));
    QCOMPARE(reloaded.displayDesktopModeForOutput(QStringLiteral("DP-1")), QStringLiteral("2560x1440@119.998Hz"));

    QVERIFY(DisplayModeController::isOutputIgnored(QStringLiteral("HEADLESS-1"), rules.ignoredOutputPrefixes));
    QVERIFY(DisplayModeController::isOutputIgnored(QStringLiteral("WL-1"), rules.ignoredOutputPrefixes));
    QVERIFY(!DisplayModeController::isOutputIgnored(QStringLiteral("DP-1"), rules.ignoredOutputPrefixes));

    QCOMPARE(DisplayModeController::chooseModeForMedia(
                 QStringLiteral("cinema"), 23.976, 1080, false, {}, QString(), rules),
             QStringLiteral("1280x720@23.976Hz"));
    QCOMPARE(DisplayModeController::chooseModeForMedia(
                 QStringLiteral("cinema"), 23.976, 1440, false, {}, QString(), rules),
             QStringLiteral("2560x1440@23.976Hz"));
}

QTEST_GUILESS_MAIN(TestDisplayMode)
