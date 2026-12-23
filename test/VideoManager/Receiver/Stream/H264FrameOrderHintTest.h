#pragma once

#include "UnitTest.h"

class H264FrameOrderHintTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testHintsParameterSet_data();
    void _testHintsParameterSet();
    void _testStopsAtReorderedFrames();
    void _testDamagedUnits();
};
