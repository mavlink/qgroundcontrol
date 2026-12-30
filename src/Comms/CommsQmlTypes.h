#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "BluetoothConfiguration.h"
#include "LinkConfiguration.h"
#include "LinkInterface.h"
#include "LinkManager.h"
#include "LogReplayConfiguration.h"
#ifndef QGC_NO_SERIAL_LINK
#include "SerialPortManager.h"
#endif

struct LinkConfigurationQmlType
{
    Q_GADGET
    QML_FOREIGN(LinkConfiguration)
    QML_NAMED_ELEMENT(LinkConfiguration)
    QML_UNCREATABLE("")
};

struct LinkInterfaceQmlType
{
    Q_GADGET
    QML_FOREIGN(LinkInterface)
    QML_NAMED_ELEMENT(LinkInterface)
    QML_UNCREATABLE("")
};

struct LinkManagerQmlType
{
    Q_GADGET
    QML_FOREIGN(LinkManager)
    QML_NAMED_ELEMENT(LinkManager)
    QML_UNCREATABLE("")
};

struct LogReplayConfigurationQmlType
{
    Q_GADGET
    QML_FOREIGN(LogReplayConfiguration)
    QML_NAMED_ELEMENT(LogReplayConfiguration)
    QML_UNCREATABLE("")
};

struct BluetoothConfigurationQmlType
{
    Q_GADGET
    QML_FOREIGN(BluetoothConfiguration)
    QML_NAMED_ELEMENT(BluetoothConfiguration)
    QML_UNCREATABLE("")
};

#ifndef QGC_NO_SERIAL_LINK
struct SerialPortManagerQmlType
{
    Q_GADGET
    QML_FOREIGN(SerialPortManager)
    QML_NAMED_ELEMENT(SerialPortManager)
    QML_UNCREATABLE("Managed by QGroundControl")
};
#endif
