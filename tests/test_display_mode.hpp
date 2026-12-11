#pragma once
#include <QObject>

class TestDisplayMode : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void matchesCinemaModesAnd4kWhenShaderActive();
    void staysDesktopWhenPolicyOff();
    void matchesRefreshOnlyAtDesktopResolution();
    void customDisplayRulesPersistAndApply();
};
