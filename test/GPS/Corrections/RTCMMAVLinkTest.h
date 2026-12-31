#pragma once

#include "UnitTest.h"

class RTCMMAVLinkTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testOutputFanout();
    void _testSharedLinkCheckFollowsProvider();
    void _testPartialOutput_data();
    void _testPartialOutput();
    void _testEmpty();
    void _testSequenceAdvances();
    void _testSlowLinkSkipsEpochs_data();
    void _testSlowLinkSkipsEpochs();
    void _testSlowLinkBoundsOversizedEpoch();
    void _testLinkReportsBacklog_data();
    void _testLinkReportsBacklog();
};
