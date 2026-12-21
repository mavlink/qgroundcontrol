#pragma once

#include "Protocols/Support/GPSProtocolTestBase.h"

/// Receiver detection: baud candidates, signature and probe detection, and cancellation.
class GPSReceiverDetectorTest : public GPSProtocolTestBase
{
    Q_OBJECT

private slots:
    void _baudCandidates();
    void _preferredReceiver();
    void _replacementReceiver();
    void _signatureDetection_data();
    void _signatureDetection();
    void _probeDetection_data();
    void _probeDetection();
    void _unidentifiedTraffic_data();
    void _unidentifiedTraffic();
    void _unsupportedInput();
    void _fixedRateProbesEveryFamily();
    void _cancellation();
};
