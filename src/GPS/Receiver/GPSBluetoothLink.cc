#include "GPSBluetoothLink.h"

#include <utility>

#include "BluetoothConfiguration.h"
#include "BluetoothDeviceReservation.h"
#include "BluetoothWorker.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(GPSBluetoothLinkLog, "GPS.Receiver.GPSBluetoothLink")

namespace {

QObject* createBluetoothDiscovery(QObject* parent)
{
    return new BluetoothConfiguration(QStringLiteral("GNSS receiver"), parent);
}

BluetoothWorker* createBluetoothWorker(const QBluetoothDeviceInfo& device, QObject* parent)
{
    BluetoothConfiguration configuration(device.name());
    configuration.setDeviceInfo(device);
    return BluetoothWorker::create(&configuration, parent);
}

}  // namespace

GPSBluetoothPlatform GPSBluetoothPlatform::system()
{
    return {
#ifdef Q_OS_IOS
        // Qt has no Classic Bluetooth sockets on iOS.
        .supported = false,
#else
        .supported = true,
#endif
        .createDiscovery = createBluetoothDiscovery,
        .createWorker = createBluetoothWorker,
        .requestPermission = BluetoothConfiguration::requestSystemPermission};
}

GPSBluetoothLink::GPSBluetoothLink(std::shared_ptr<GPSPipe> pipe, QBluetoothDeviceInfo device, GPSBluetoothPlatform platform,
                                   std::unique_ptr<BluetoothDeviceReservation> reservation, QObject* parent)
    : GPSPipeLink(std::move(pipe), parent)
    , _device(std::move(device))
    , _platform(std::move(platform))
    , _reservation(std::move(reservation))
{
    if (_platform.requestPermission) {
        setPermissionPending(true);
    }
    qCDebug(GPSBluetoothLinkLog) << this;
}

GPSBluetoothLink::~GPSBluetoothLink()
{
    // Destroy the socket before releasing its address.
    delete _worker.data();
    qCDebug(GPSBluetoothLinkLog) << this;
}

void GPSBluetoothLink::openLink()
{
    if (!_platform.requestPermission) {
        _connect();
        return;
    }
    _platform.requestPermission(this, [this](bool granted) {
        if (_ended || sessionClosed()) {
            return;
        }
        if (granted) {
            setPermissionPending(false);
            _connect();
        } else {
            _ended = true;
            linkClosed(tr("Bluetooth permission was denied"), GPSOpenStatus::PermissionDenied);
        }
    });
}

void GPSBluetoothLink::_connect()
{
    _worker = _platform.createWorker ? _platform.createWorker(_device, this) : nullptr;
    if (!_worker) {
        _end(tr("Bluetooth is not available"));
        return;
    }
    (void) connect(_worker, &BluetoothWorker::connected, this, [this]() { linkOpened(); });
    (void) connect(_worker, &BluetoothWorker::dataReceived, this, [this](const QByteArray& data) { linkReceived(data); });
    // Not dataSent(), which only says that the socket has queued the bytes.
    (void) connect(_worker, &BluetoothWorker::bytesWritten, this, [this](qint64 bytes) { linkWrote(bytes); });
    (void) connect(_worker, &BluetoothWorker::errorOccurred, this, &GPSBluetoothLink::_end);
    // A failure reports its error first, which is then the reason the user reads.
    (void) connect(_worker, &BluetoothWorker::disconnected, this, [this]() { _end(tr("the Bluetooth device disconnected")); });
    _worker->connectLink();
}

void GPSBluetoothLink::_end(const QString& detail)
{
    if (std::exchange(_ended, true)) {
        return;
    }
    qCDebug(GPSBluetoothLinkLog) << "Link ended:" << detail;
    linkClosed(detail);
    if (_worker) {
        // Queued, as the worker reports from inside its own handlers: after a service error it goes on to search the
        // device for another service, which stopping it prevents.
        (void) QMetaObject::invokeMethod(_worker.data(), &BluetoothWorker::disconnectLink, Qt::QueuedConnection);
    }
}

void GPSBluetoothLink::writeLink(const QByteArray& bytes)
{
    if (_worker && !_ended) {
        _worker->writeData(bytes);
    }
}

void GPSBluetoothLink::closeLink()
{
    if (!std::exchange(_ended, true) && _worker) {
        _worker->disconnectLink();
    }
}
