#pragma once

#include <optional>

#include <QtCore/QByteArrayView>

#include "GPSReceiverConfig.h"

/// Antenna reference point reported by an RTCM 1005 or 1006 station message.
struct RTCMStationPosition
{
    GPSEllipsoidPosition position;
    /// Height above the survey marker, separate from the reference point's ellipsoid height (1006 only).
    std::optional<double> antennaHeightMeters;

    [[nodiscard]] static std::optional<RTCMStationPosition> fromFrame(QByteArrayView frame);
};
