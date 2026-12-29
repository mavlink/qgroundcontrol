#pragma once

#include "BaseClasses/VehicleTestManualConnect.h"

/// What MockLink sends in batches after a request: the parameter list, the standard modes and log data
class MockLinkTransferTest : public VehicleTestManualConnect
{
    Q_OBJECT

private slots:
    void _batchesStopWithTheTransfer_data();
    void _batchesStopWithTheTransfer();
    void _repeatedRequestStartsOver();
    void _cancelledTransferStops_data();
    void _cancelledTransferStops();
    void _highLatencyLinkServesOnlyModes();
    void _disconnectEndsTransfer();
    void _modesNotAnnouncedWithoutConnectSequence();

private:
    /// Hands the messages to MockLink in one write, so it handles them all before it sends the first batch
    void _send(const QList<mavlink_message_t>& messages);
    /// Waits long enough for a timer that still runs to have sent many batches
    void _verifyNoMoreBatches();
};
