#pragma once

#include "UnitTest.h"

/// What DisplayOrientationTracker reads from access units that arrived damaged.
class DisplayOrientationTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testDamagedUnits_data();
    void _testDamagedUnits();
};
