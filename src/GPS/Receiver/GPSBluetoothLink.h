#pragma once

#include <chrono>
#include <functional>
#include <memory>

#include <QtBluetooth/QBluetoothDeviceInfo>
#include <QtCore/QByteArray>
#include <QtCore/QDeadlineTimer>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>

#include "GPSTransport.h"

class BluetoothDeviceReservation;
class BluetoothWorker;
class GPSBluetoothDiscovery;
class GPSRelayInput;
class QThread;

/// Bluetooth services used by both receivers. Tests can supply a scripted radio.
struct GPSBluetoothPlatform
{
    [[nodiscard]] static GPSBluetoothPlatform system();

    bool supported = false;
    std::function<GPSBluetoothDiscovery*(QObject* parent)> createDiscovery;
    std::function<BluetoothWorker*(const QBluetoothDeviceInfo& device, QObject* parent)> createWorker;
    /// The callback must not run after the context is destroyed.
    std::function<void(QObject* context, std::function<void(bool granted)> answer)> requestPermission;
    /// How long connecting may take, once permission is granted.
    std::chrono::milliseconds openTimeout{30000};
    /// Whether each worker gets a thread of its own, which can then block without blocking the application.
    bool workerThread = false;
};

/// Runs the Classic Bluetooth worker of one receiver session, for the GPSRelayDevice connected to it. The link itself,
/// and with it the permission request, stays on the application's thread. The first error ends the link so that GPSReceiverConnectionPolicy owns all retries, including
/// failures during setup.
class GPSBluetoothLink : public QObject
{
    Q_OBJECT

public:
    GPSBluetoothLink(QBluetoothDeviceInfo device, GPSBluetoothPlatform platform, std::unique_ptr<BluetoothDeviceReservation> reservation, std::shared_ptr<GPSRelayInput> input,
                     QObject* parent = nullptr);
    /// Reports closed(), as the link can go before its session at shutdown.
    ~GPSBluetoothLink() override;

    const QBluetoothDeviceInfo& device() const { return _device; }

    /// Does nothing once @a session is cancelled, also when the user grants the permission only then.
    void open(const GPSCancelToken& session);
    /// Drops @a bytes that would be sent after @a deadline or the session's cancellation.
    void write(const QByteArray& bytes, const QDeadlineTimer& deadline);
    /// Disconnects the device and deletes the link once its worker is done, which a blocked write can delay.
    void close();

signals:
    void connecting();
    void opened();
    /// The input has new bytes. Emitted on the worker's thread.
    void received();
    void wrote(qint64 bytes);
    void writeExpired(qint64 bytes);
    void closed(const QString& reason, GPSOpenStatus openFailure);

private:
    void _connect();
    void _end(const QString& reason, GPSOpenStatus openFailure = GPSOpenStatus::Error);
    void _stopWorker();

    const QBluetoothDeviceInfo _device;
    const GPSBluetoothPlatform _platform;
    const std::unique_ptr<BluetoothDeviceReservation> _reservation;
    const std::shared_ptr<GPSRelayInput> _input;
    GPSCancelToken _session;
    QPointer<BluetoothWorker> _worker;
    /// Null for a worker on the application's thread. It deletes its worker when it finishes.
    QThread* _workerThread = nullptr;
    bool _ended = false;
    bool _stopping = false;
};
