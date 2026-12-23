#pragma once

#include <utility>

#include <QtCore/QHash>
#include <QtCore/QMultiHash>
#include <QtCore/QObject>
#include <QtCore/QQueue>
#include <QtCore/QSet>

#include "VehicleTypes.h"

class MavCommandQueue;
class RequestMessageCoordinator;
class Vehicle;

/// \brief Tracks per-component MAVLink message intervals and mediates SET_MESSAGE_INTERVAL
/// commands plus MESSAGE_INTERVAL request/response flows.
///
/// Layers on top of MavCommandQueue (for SET_MESSAGE_INTERVAL) and
/// RequestMessageCoordinator (for MESSAGE_INTERVAL queries).

class MessageIntervalManager : public QObject, public VehicleTypes
{
    Q_OBJECT

public:
    MessageIntervalManager(Vehicle* vehicle, MavCommandQueue* commandQueue, RequestMessageCoordinator* reqMsgCoord);

    /// Returns the last-known rate (Hz) for (compId, msgId). If unknown, issues an
    /// asynchronous MESSAGE_INTERVAL request and returns 0.
    int32_t getMessageRate(uint8_t compId, uint16_t msgId);

    /// Sends MAV_CMD_SET_MESSAGE_INTERVAL to update the rate for the given message id,
    /// then requests MESSAGE_INTERVAL on ack to confirm the new rate.
    /// Requests to a component are sent one at a time, so that each ack can be attributed. A new
    /// request replaces one for the same message which hasn't been sent yet. An unanswered request is
    /// sent again, unless a newer one for the same message is waiting or the link has a high latency.
    /// Does nothing for a rate the component has already refused (MAV_RESULT_DENIED or
    /// MAV_RESULT_UNSUPPORTED), so callers can repeat requests without re-asking for
    /// messages the vehicle can't send. Set retryRefused for a request the user made, which
    /// is sent regardless; the refusal is forgotten if the component now accepts it.
    void setMessageRate(uint8_t compId, uint16_t msgId, int32_t rate, bool retryRefused = false);

    /// Decode a MESSAGE_INTERVAL message and update the cache, emitting a change
    /// signal if the rate changed.
    void handleMessageInterval(const mavlink_message_t& message);

signals:
    void mavlinkMsgIntervalsChanged(uint8_t compid, uint16_t msgId, int32_t rate);

private:
    using MavCompMsgId = std::pair<uint8_t /* compId */, uint16_t /* msgId */>;

    struct SetRateRequest
    {
        uint16_t msgId;
        int32_t rate;
        bool retryRefused;
        int tries = 0;
    };

    static void _requestMessageIntervalResultHandler(void* resultHandlerData, MAV_RESULT result, RequestMessageResultHandlerFailureCode_t failureCode,
                                                     const mavlink_message_t& message);
    static void _setMessageRateCommandResultHandler(void* resultHandlerData, int compId, const mavlink_command_ack_t& ack, MavCmdResultFailureCode_t failureCode);

    void _requestMessageInterval(uint8_t compId, uint16_t msgId, bool rateChanged);
    void _sendQueuedMessageIntervalRequest(uint8_t compId);
    void _sendQueuedMessageRate(uint8_t compId);
    int _maxSetRateTries() const;
    /// Index of the request for msgId behind the head, which is in flight, or -1
    static qsizetype _unsentIndex(const QQueue<SetRateRequest>& queue, uint16_t msgId);
    bool _messageRateRefused(uint8_t compId, uint16_t msgId, int32_t rate) const;

    Vehicle* _vehicle = nullptr;
    MavCommandQueue* _commandQueue = nullptr;
    RequestMessageCoordinator* _reqMsgCoord = nullptr;

    QHash<MavCompMsgId, int32_t> _mavlinkMsgIntervals;
    QMultiHash<uint8_t, uint16_t> _unsupportedMessageIds;     ///< MESSAGE_INTERVAL queries which were refused
    QHash<uint8_t, QQueue<uint16_t>> _intervalRequestQueues;  ///< Per component; the head is in flight
    QMultiHash<MavCompMsgId, int32_t> _refusedSetRates;       ///< SET_MESSAGE_INTERVAL requests which were refused
    QHash<uint8_t, QQueue<SetRateRequest>> _setRateQueues;    ///< Per component; the head is in flight
    QSet<uint8_t> _lateSetRateAcks;                           ///< Components whose acks may be late ones for an earlier request, until their queue is empty
};
