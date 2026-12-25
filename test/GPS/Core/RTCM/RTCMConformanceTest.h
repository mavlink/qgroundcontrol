#pragma once

#include "UnitTest.h"

/// RTCM3 framing against fixed CRC vectors and a corpus that the frame decoder and framer must agree on.
class RTCMConformanceTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _crc24q_data();
    void _crc24q();
    void _sharedCorpus_data();
    void _sharedCorpus();
    void _strictValidation_data();
    void _strictValidation();
    void _frameFields_data();
    void _frameFields();
    void _msmHeader_data();
    void _msmHeader();
    void _stationPosition_data();
    void _stationPosition();
    void _invalidStationPosition();
    void _repeatedMalformedPreambles();
};
