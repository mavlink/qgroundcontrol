#pragma once

#include <atomic>
#include <memory>

#include <QtCore/QPointer>

#include "BluetoothConfiguration.h"
#include "LinkInterface.h"

class BluetoothDeviceReservation;
class BluetoothWorker;
class QThread;

class BluetoothLink : public LinkInterface
{
    Q_OBJECT
    friend class BluetoothWorkerTest;

public:
    explicit BluetoothLink(SharedLinkConfigurationPtr& config, std::unique_ptr<BluetoothDeviceReservation> reservation, QObject* parent = nullptr);
    ~BluetoothLink() override;

    bool isConnected() const override;
    void disconnect() override;

private slots:
    void _writeBytes(const QByteArray& bytes) override;
    void _onConnected();
    void _onDisconnected();
    void _onErrorOccurred(const QString& errorString);
    void _onDataReceived(const QByteArray& data);
    void _onDataSent(const QByteArray& data);
    void _onRssiUpdated(qint16 rssi);

private:
    bool _connect() override;
    void _attachWorker();
    void _checkPermission();
    void _handlePermission(bool granted);

    const std::unique_ptr<BluetoothDeviceReservation> _reservation;
    BluetoothConfiguration* _bluetoothConfig = nullptr;
    QPointer<BluetoothWorker> _worker;
    QPointer<QThread> _workerThread;
    bool _connectPending = false;
    bool _permissionRequestPending = false;
    bool _workerReady = false;
    std::atomic<bool> _connectedCache{false};
    std::atomic<bool> _disconnectedEmitted{false};
};
