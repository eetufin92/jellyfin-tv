#include "test_display_mode.hpp"
#include "system/DisplayModeController.hpp"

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

QTEST_GUILESS_MAIN(TestDisplayMode)
