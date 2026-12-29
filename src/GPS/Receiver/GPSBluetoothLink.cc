#include "GPSBluetoothLink.h"

#include <chrono>
#include <utility>

#include <QtCore/QThread>

#include "BluetoothConfiguration.h"
#include "BluetoothDeviceReservation.h"
#include "BluetoothWorker.h"
#include "GPSBluetoothDiscovery.h"
#include "GPSRelayDevice.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(GPSBluetoothLinkLog, "GPS.Receiver.GPSBluetoothLink")

namespace {

/// How long the application's exit waits for a worker whose write is blocked.
constexpr std::chrono::seconds WORKER_SHUTDOWN_TIMEOUT{3};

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
        .createDiscovery = GPSBluetoothDiscovery::createSystem,
        .createWorker = createBluetoothWorker,
        .requestPermission = BluetoothConfiguration::requestSystemPermission,
        .workerThread = !BluetoothWorker::needsApplicationThread(BluetoothConfiguration::BluetoothMode::ModeClassic)};
}

GPSBluetoothLink::GPSBluetoothLink(QBluetoothDeviceInfo device, GPSBluetoothPlatform platform, std::unique_ptr<BluetoothDeviceReservation> reservation,
                                   std::shared_ptr<GPSRelayInput> input, QObject* parent)
    : QObject(parent)
    , _device(std::move(device))
    , _platform(std::move(platform))
    , _reservation(std::move(reservation))
    , _input(std::move(input))
{
    qCDebug(GPSBluetoothLinkLog) << this;
}

GPSBluetoothLink::~GPSBluetoothLink()
{
    // Destroy the socket before releasing its address.
    if (_workerThread) {
        _stopWorker();
        if (!_workerThread->wait(WORKER_SHUTDOWN_TIMEOUT)) {
            qCWarning(GPSBluetoothLinkLog) << "Leaking the thread of a Bluetooth worker that does not stop";
            // Destroying a running thread would abort the application.
            _workerThread->setParent(nullptr);
        }
    } else {
        delete _worker.data();
    }
    emit closed({}, GPSOpenStatus::Error);
    qCDebug(GPSBluetoothLinkLog) << this;
}

void GPSBluetoothLink::open(const GPSCancelToken& session)
{
    _session = session;
    if (_session.isCancelled()) {
        return;
    }
    if (!_platform.requestPermission) {
        _connect();
        return;
    }
    _platform.requestPermission(this, [this](bool granted) {
        if (granted) {
            _connect();
        } else {
            _end(tr("Bluetooth permission was denied"), GPSOpenStatus::PermissionDenied);
        }
    });
}

void GPSBluetoothLink::_connect()
{
    // The session's request to close can still be on its way.
    if (_ended || _session.isCancelled()) {
        return;
    }
    auto* const worker = _platform.createWorker ? _platform.createWorker(_device, _platform.workerThread ? nullptr : this) : nullptr;
    if (!worker) {
        _end(tr("Bluetooth is not available"));
        return;
    }
    _worker = worker;
    (void) connect(worker, &BluetoothWorker::connected, this, &GPSBluetoothLink::opened);
    const auto store = [this](const QByteArray& bytes) {
        if (_input->append(bytes)) {
            emit received();
        }
    };
    (void) connect(worker, &BluetoothWorker::dataReceived, this, store, Qt::DirectConnection);
    // Not dataSent(), which only says that the socket has queued the bytes.
    (void) connect(worker, &BluetoothWorker::bytesWritten, this, &GPSBluetoothLink::wrote);
    (void) connect(worker, &BluetoothWorker::writeExpired, this, &GPSBluetoothLink::writeExpired);
    (void) connect(worker, &BluetoothWorker::errorOccurred, this, [this](const QString& error) { _end(error); });
    // A failure reports its error first, which is then the reason the user reads.
    (void) connect(worker, &BluetoothWorker::disconnected, this, [this]() { _end(tr("the Bluetooth device disconnected")); });
    if (_platform.workerThread) {
        _workerThread = new QThread(this);
        _workerThread->setObjectName(QStringLiteral("GPSBluetooth"));
        (void) worker->moveToThread(_workerThread);
        (void) connect(_workerThread, &QThread::finished, worker, &QObject::deleteLater);
        _workerThread->start();
    }
    emit connecting();
    (void) QMetaObject::invokeMethod(worker, &BluetoothWorker::connectLink);
}

void GPSBluetoothLink::_end(const QString& reason, GPSOpenStatus openFailure)
{
    if (std::exchange(_ended, true)) {
        return;
    }
    qCDebug(GPSBluetoothLinkLog) << "Link ended:" << reason;
    emit closed(reason, openFailure);
    if (_worker) {
        // Queued, as the worker reports from inside its own handlers: after a service error it goes on to search the
        // device for another service, which stopping it prevents.
        (void) QMetaObject::invokeMethod(_worker.data(), &BluetoothWorker::disconnectLink, Qt::QueuedConnection);
    }
}

void GPSBluetoothLink::write(const QByteArray& bytes, const QDeadlineTimer& deadline)
{
    if (!_worker || _ended) {
        return;
    }
    // Checked on the worker's thread, which can be as late as this one.
    (void) QMetaObject::invokeMethod(_worker.data(), [worker = _worker.data(), session = _session, bytes, deadline]() {
        if (!session.isCancelled()) {
            worker->writeData(bytes, deadline);
        }
    });
}

void GPSBluetoothLink::close()
{
    _ended = true;
    if (_workerThread) {
        // Before the worker is stopped, so that its end cannot be missed.
        (void) connect(_workerThread, &QThread::finished, this, &QObject::deleteLater);
    } else {
        deleteLater();
    }
    _stopWorker();
}

void GPSBluetoothLink::_stopWorker()
{
    if (!_worker || std::exchange(_stopping, true)) {
        return;
    }
    (void) QMetaObject::invokeMethod(_worker.data(), [worker = _worker.data(), thread = _workerThread]() {
        worker->disconnectLink();
        if (thread) {
            thread->quit();
        }
    });
}
