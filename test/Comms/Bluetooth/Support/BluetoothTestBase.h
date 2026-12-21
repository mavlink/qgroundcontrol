#pragma once

#include <QtCore/QRegularExpression>

#include "UnitTest.h"

class BluetoothTestBase : public UnitTest
{
    Q_OBJECT

protected slots:
    void init() override
    {
        UnitTest::init();

        // Headless CI can lack a Bluetooth adapter or a running BlueZ service.
        ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("Cannot find a compatible running Bluez")));
        ignoreLogMessage("qt.bluetooth", QtWarningMsg, QRegularExpression(QStringLiteral("LE controller has invalid adapter")));
        ignoreLogMessage("qt.bluetooth.bluez", QtInfoMsg, QRegularExpression(QStringLiteral("Missing CAP_NET_ADMIN")));
        ignoreLogMessage("qt.bluetooth.bluez", QtWarningMsg,
                         QRegularExpression(QStringLiteral("Cannot open HCI socket|Cannot determine bluetoothd version|"
                                                           "Disabling Qt Bluetooth LE feature|Cannot find Bluez 5 adapter")));
        ignoreLogMessage("qt.bluetooth.darwin", QtWarningMsg, QRegularExpression(QStringLiteral("no valid device found|Default Bluetooth controller is OFF")));
    }
};
