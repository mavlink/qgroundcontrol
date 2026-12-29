#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "GPSReceiverDescriptor.h"
#include "GPSReceiverReports.h"
#include "RTCMMessageCount.h"

// QGCGPSCore builds without QML, so its value types are registered here.

struct GPSReceiverPresentationQmlType
{
    Q_GADGET
    QML_FOREIGN(GPSReceiverPresentation)
    QML_VALUE_TYPE(gpsReceiverPresentation)
    QML_STRUCTURED_VALUE
};

struct RTCMMessageCountQmlType
{
    Q_GADGET
    QML_FOREIGN(RTCMMessageCount)
    QML_VALUE_TYPE(rtcmMessageCount)
    QML_STRUCTURED_VALUE
};

// Registers GPSFixQuality's values as a namespace, so QML names fix types instead of numbers.
namespace GPSFixQualityForeign {

Q_NAMESPACE
QML_NAMED_ELEMENT(GPSFixQuality)
QML_FOREIGN_NAMESPACE(GPSFixQualities)

}  // namespace GPSFixQualityForeign

namespace GPSConstellationForeign {

Q_NAMESPACE
QML_NAMED_ELEMENT(GPSConstellation)
QML_FOREIGN_NAMESPACE(GPSConstellations)

}  // namespace GPSConstellationForeign

struct GPSConstellationCountQmlType
{
    Q_GADGET
    QML_FOREIGN(GPSConstellationCount)
    QML_VALUE_TYPE(gpsConstellationCount)
};

struct GPSSatelliteQmlType
{
    Q_GADGET
    QML_FOREIGN(GPSSatellite)
    QML_VALUE_TYPE(gpsSatellite)
};
