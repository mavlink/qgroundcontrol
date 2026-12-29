#pragma once

#include "UnitTest.h"

/// The link another thread serves: GPSRelayDevice and GPSRelayTransport beyond what GPSTransportContractTest checks.
class GPSRelayTransportTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _openFollowsLink_data();
    void _openFollowsLink();
    void _openTimeoutStartsWithConnection();
    void _endFollowsInput();
    void _inputBeforeOpen();
    void _bufferedReceipts();
    void _correctionDeadline();
    void _overflowEndsSession();
    void _writeOutcome_data();
    void _writeOutcome();
    void _sessionEndReachesLink();
    void _bytesCrossThreadsInOrder();
    void _linkEndsBeforeSessionStarts();
};
