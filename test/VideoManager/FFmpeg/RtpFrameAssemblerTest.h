#pragma once

#include "UnitTest.h"

/// When RtpFrameAssembler gives a frame out, and what it makes of packets that are out of order, lost or not the
/// stream's.
class RtpFrameAssemblerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testFramesEndAtMarker_data();
    void _testFramesEndAtMarker();
    void _testWrongMarkersDontEndFrames_data();
    void _testWrongMarkersDontEndFrames();
    void _testPacketsOutOfOrder_data();
    void _testPacketsOutOfOrder();
    void _testLostPackets_data();
    void _testLostPackets();
    void _testParameterSetsGoWithNextFrame();
    void _testSenderStartsOver();
    void _testStrayPacketsChangeNothing_data();
    void _testStrayPacketsChangeNothing();
    void _testSkipsWhatIsNoRtpOfTheStream();
    void _testDamagedPackets_data();
    void _testDamagedPackets();
};
