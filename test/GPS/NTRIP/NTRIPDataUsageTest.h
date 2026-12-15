#pragma once

#include "NTRIP/Support/NTRIPTestBase.h"

class NTRIPDataUsageTest : public GPSTest::NTRIPTestBase
{
    Q_OBJECT

    void _receiveToTheLimit(GPSTest::MockNTRIPTransport* transport, qint64 bytes);

private slots:
    void _dataLimitWarning();
    void _dataCapEndsTheConnection();
    void _dataCapCountsOneRunOfTheConnection();
    void _dataCapEndsWithConnectOrAHigherCap_data();
    void _dataCapEndsWithConnectOrAHigherCap();
    void _dataCapLoweredBelowTheCount();
    void _limitEditedDuringBackoff();
    void _dataCapAcrossFailover();
    void _dataCapStopsSocketReads();
};
