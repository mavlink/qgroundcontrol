#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "GPSBluetoothDiscovery.h"
#include "GPSCorrectionManager.h"
#include "GPSCorrectionSelector.h"
#include "GPSFixedBaseEcef.h"
#include "GPSManager.h"
#include "GPSReceiver.h"
#include "GPSReceiverDiagnostics.h"
#include "GPSReceiverFactGroup.h"
#include "GPSReceiverRecorder.h"
#include "GPSReceiverSerialPorts.h"
#include "GPSSiteAveraging.h"
#include "GPSSolutionHistory.h"
#include "NTRIPConnectionStats.h"
#include "NTRIPManager.h"
#include "NTRIPSourceTableController.h"
#include "PositionManager.h"

#define QGC_GPS_QML_TYPE(Type, Reason) \
    struct Type##QmlType               \
    {                                  \
        Q_GADGET                       \
        QML_FOREIGN(Type)              \
        QML_NAMED_ELEMENT(Type)        \
        QML_UNCREATABLE(Reason)        \
    };

QGC_GPS_QML_TYPE(GPSBluetoothDiscovery, "Provided by GPSReceiver")
QGC_GPS_QML_TYPE(GPSCorrectionManager, "Provided by the GPS manager")
QGC_GPS_QML_TYPE(GPSManager, "Owned by QGroundControl")
QGC_GPS_QML_TYPE(GPSReceiver, "Managed by GPSManager")
QGC_GPS_QML_TYPE(GPSReceiverFactGroup, "Provided by GPSReceiver")
QGC_GPS_QML_TYPE(GPSReceiverRecorder, "Provided by GPSReceiver")
QGC_GPS_QML_TYPE(GPSSiteAveraging, "Provided by GPSReceiver")
QGC_GPS_QML_TYPE(GPSSolutionHistory, "Provided by GPSReceiver")
QGC_GPS_QML_TYPE(NTRIPConnectionStats, "")
QGC_GPS_QML_TYPE(NTRIPManager, "Provided by the GPS manager")
QGC_GPS_QML_TYPE(NTRIPSourceTableController, "")
QGC_GPS_QML_TYPE(PositionManager, "Created by QGroundControl")

#undef QGC_GPS_QML_TYPE

struct GPSFixedBaseEcefQmlType
{
    Q_GADGET
    QML_FOREIGN(GPSFixedBaseEcef)
    QML_NAMED_ELEMENT(GPSFixedBaseEcef)
};

struct GPSBluetoothDeviceQmlType
{
    Q_GADGET
    QML_FOREIGN(GPSBluetoothDevice)
    QML_VALUE_TYPE(gpsBluetoothDevice)
};

struct GPSCorrectionStreamQmlType
{
    Q_GADGET
    QML_FOREIGN(GPSCorrectionStream)
    QML_VALUE_TYPE(gpsCorrectionStream)
    QML_STRUCTURED_VALUE
};

struct GPSFixPeriodQmlType
{
    Q_GADGET
    QML_FOREIGN(GPSFixPeriod)
    QML_VALUE_TYPE(gpsFixPeriod)
};

struct GPSReceiverDiagnosticsQmlType
{
    Q_GADGET
    QML_FOREIGN(GPSReceiverDiagnostics)
    QML_VALUE_TYPE(gpsReceiverDiagnostics)
};

struct GPSSerialPortEntryQmlType
{
    Q_GADGET
    QML_FOREIGN(GPSSerialPortEntry)
    QML_VALUE_TYPE(gpsSerialPortEntry)
    QML_STRUCTURED_VALUE
};

struct GPSSolutionReadingQmlType
{
    Q_GADGET
    QML_FOREIGN(GPSSolutionReading)
    QML_VALUE_TYPE(gpsSolutionReading)
};

struct RTCMStationStatusQmlType
{
    Q_GADGET
    QML_FOREIGN(RTCMStationStatus)
    QML_VALUE_TYPE(rtcmStationStatus)
};
