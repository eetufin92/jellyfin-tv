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

QTEST_GUILESS_MAIN(TestDisplayMode)
