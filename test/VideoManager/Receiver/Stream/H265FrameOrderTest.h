#pragma once

#include "UnitTest.h"

class H265FrameOrderTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testReadsRecord_data();
    void _testReadsRecord();
    void _testDamagedRecords();
};
