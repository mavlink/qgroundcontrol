#pragma once

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <utility>

#include <QtCore/QSemaphore>

#include "GPSCancellation.h"
#include "GPSTransport.h"
#include "Protocols/Support/ScriptedReceiver.h"

namespace GPSTest {

struct PassiveTransportState
{
    unsigned replyAt = 0;
    std::atomic_uint baud = 0;
    std::atomic_uint baudChanges = 0;
    std::atomic_uint writes = 0;
    QSemaphore reading;
    QSemaphore releaseRead;
};

/// Replies once at the selected rate, rejecting all others. With no reply rate the first read blocks
/// until the test releases it, so a scan can be cancelled without waiting for a real baud timeout.
inline auto passiveSerialFactory(const std::shared_ptr<PassiveTransportState>& state)
{
    return [state](const QString&, GPSCancelToken cancelToken) -> std::unique_ptr<GPSTransport> {
        auto transport = std::make_unique<ScriptedReceiver>(std::move(cancelToken));
        transport->setBaudrateHandler([state, link = transport.get()](unsigned baud) -> std::optional<bool> {
            state->baud = baud;
            ++state->baudChanges;
            if (state->replyAt) {
                if (baud != state->replyAt) {
                    return false;
                }
                link->queueReply("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47\r\n");
            }
            return true;
        });
        transport->setReadHandler([state, link = transport.get()](uint8_t*, int, std::chrono::milliseconds) -> std::optional<GPSReadResult> {
            if (link->hasQueuedReadData()) {
                return std::nullopt;
            }
            state->reading.release();
            state->releaseRead.acquire();
            return GPSReadResult{GPSReadStatus::Cancelled};
        });
        transport->setWriteHandler([state](const QByteArray&, const ScriptedReceiver::WriteContext&) -> std::optional<GPSWriteResult> {
            ++state->writes;
            return GPSWriteResult{GPSWriteStatus::Error};
        });
        return transport;
    };
}

}  // namespace GPSTest
