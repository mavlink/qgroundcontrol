#pragma once

#include "RTCMMAVLink.h"

namespace GPSTest {

/// A MAVLink output that can reject a particular packet of each frame, including its empty terminator.
struct ScriptedCorrectionLink
{
    QList<RTCMMAVLink::VehicleFix> vehicles{};
    int rejectAt = 0;
    QList<GPSRTCMPacket> attempts{};

    RTCMMAVLink::Output output()
    {
        return {.send =
                    [this, index = 0](const GPSRTCMPacket& packet) mutable {
                        attempts.append(packet);
                        return ++index != rejectAt;
                    },
                .vehicles = vehicles};
    }
};

}  // namespace GPSTest
