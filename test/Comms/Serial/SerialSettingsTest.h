#pragma once

#include "UnitTest.h"

class SerialSettingsTest : public UnitTest
{
    Q_OBJECT
private slots:
    void _hotplugKeepsPortIdentity();
    void _portWithoutFlowControlGetsNone();
    void _losingItsConfigurationIsQuiet();
    void _portCanBeTypedOrChosenAsALink();
    void _pathCanBeTypedWithNoPortPluggedIn();
    void _defaultBecomesALinkOnceItAppears();
    void _caseOnlyMatchesKeepTheExactPath();
};
