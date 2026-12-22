#pragma once

#include "UnitTest.h"

/// ArduPilot motor layouts and SERVOn_FUNCTION remapping, which need no vehicle
class APMMotorLayoutTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _loadLayout_data();
    void _loadLayout();
    void _allLayoutsValid();
    void _motorFunction();
    void _remapServoFunctions_data();
    void _remapServoFunctions();
};
