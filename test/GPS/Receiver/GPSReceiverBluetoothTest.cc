#include "GPSReceiverBluetoothTest.h"

#include <array>
#include <chrono>
#include <cmath>
#include <utility>

#include <QtBluetooth/QBluetoothAddress>
#include <QtBluetooth/QBluetoothDeviceInfo>
#include <QtCore/QCoreApplication>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QSemaphore>

#include "BluetoothDeviceReservation.h"
#include "GPSObservation.h"
#include "GPSReceiver.h"
#include "GPSReceiverFactGroup.h"
#include "GPSTransport.h"
#include "ManualScheduler.h"
#include "Protocols/Support/GPSBaseStationConfigs.h"
#include "Protocols/Support/GPSProtocolTestData.h"
#include "Protocols/Support/UBXReceiverModel.h"
#include "Protocols/fixtures/GPSFixtureExpectations.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"
#include "Receiver/Support/ScriptedBluetooth.h"

using namespace std::chrono_literals;
using namespace GPSTest;

namespace {

constexpr const char* kReceiverLog = "GPS.Receiver.GPSReceiver";
/// The driver of a passive receiver, which reports the read that found its link ended.
constexpr const char* kPassiveLog = "GPS.Protocols.Passive";

/// Use a saved Classic receiver without scanning.
GPSReceiver::Configuration bluetoothConfiguration(bool autoConnect = false)
{
    auto configuration = receiverConfiguration(kPassiveManufacturer);
    configuration.connectionType = RTKSettings::Bluetooth;
    configuration.bluetoothName = QStringLiteral("Survey receiver");
    configuration.bluetoothAddress = QStringLiteral("00:11:22:AA:BB:CC");
    configuration.forwardReceiverRtcm = false;
    configuration.autoConnect = autoConnect;
    return configuration;
}

}  // namespace

void GPSReceiverBluetoothTest::_passiveReceiverOverBluetooth()
{
    ScriptedBluetooth bluetooth;
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    GPSReceiver receiver(nullptr, nullptr, {.bluetooth = &side});
    QVERIFY(receiver.bluetoothSupported());
    const auto configuration = bluetoothConfiguration();
    receiver.setConfiguration(configuration);
    QCOMPARE(receiver.effectiveConnectionType(), RTKSettings::Bluetooth);
    QVERIFY(receiver.canConnect());
    QVERIFY(receiver.connectReceiver());
    // The device's own name reads better than its address, which tells two devices of one name apart.
    QCOMPARE(receiver.activeEndpoint(), QStringLiteral("Survey receiver (00:11:22:AA:BB:CC)"));

    // The session's worker asks for the link from its thread, and the link's end connects the device on this one.
    QTRY_VERIFY_WITH_TIMEOUT(bluetooth.worker() && bluetooth.asked().connects == 1, TestTimeout::mediumMs());
    QCOMPARE(bluetooth.asked().device.address(), QBluetoothAddress(configuration.bluetoothAddress));
    QCOMPARE(bluetooth.asked().device.name(), configuration.bluetoothName);
    QVERIFY(!receiver.facts()->telemetryAvailable());
    bluetooth.worker()->accept();
    QTRY_VERIFY_WITH_TIMEOUT(receiver.facts()->telemetryAvailable(), TestTimeout::mediumMs());

    // A u-blox receiver's recorded output arrives as a radio delivers it: in pieces that cut its messages.
    const QByteArray recording = dataFile(FIXTURE_DIR, QStringLiteral("navigation.ubx"));
    QVERIFY(!recording.isEmpty());
    for (qsizetype sent = 0; sent < recording.size(); sent += 37) {
        bluetooth.worker()->receive(recording.mid(sent, 37));
    }
    QTRY_VERIFY_WITH_TIMEOUT(receiver.acceptedPositionObservation(GPSObservation::PositionUse::GroundStation), TestTimeout::mediumMs());
    const QGeoCoordinate position = receiver.acceptedPositionObservation(GPSObservation::PositionUse::GroundStation)->coordinate();
    QVERIFY(std::abs(position.latitude() - GPSFixture::navigation[0].latitude) < 1e-6);
    QVERIFY(std::abs(position.longitude() - GPSFixture::navigation[0].longitude) < 1e-6);
    QCOMPARE(receiver.detectedReceiver(), gpsInputProtocolName(GPSType::ublox));
    QTRY_VERIFY_WITH_TIMEOUT(receiver.facts()->satellites().size() > 0, TestTimeout::mediumMs());
    // A receiver that is not configured is sent nothing.
    QVERIFY(bluetooth.asked().written.isEmpty());

    // The loss of the link ends the session with what the Bluetooth socket said of it.
    const QString lost = QStringLiteral("The remote host closed the connection");
    expectLogMessage(kPassiveLog, QtWarningMsg, QRegularExpression(QStringLiteral("Receiver read failed.*%1").arg(lost)));
    expectLogMessage(kReceiverLog, QtWarningMsg, QRegularExpression(QStringLiteral("GPS device error, connection lost:.*%1").arg(lost)));
    bluetooth.worker()->lose(lost);
    QTRY_VERIFY_WITH_TIMEOUT(!receiver.hasReceiver(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QCOMPARE(receiver.errorMessage(), GPSReceiver::tr("Receiver connection lost: %1. Check the device and reconnect.").arg(lost));
    // The worker is stopped and goes with the session's end of the link.
    QTRY_VERIFY_WITH_TIMEOUT(bluetooth.workers.last().isNull(), TestTimeout::mediumMs());
    QCOMPARE(bluetooth.asked().disconnects.load(), 1);
    QCOMPARE(bluetooth.asked().connects.load(), 1);
}

void GPSReceiverBluetoothTest::_openIsRefused_data()
{
    QTest::addColumn<QString>("refusal");
    QTest::addColumn<QString>("reason");
    QTest::newRow("device") << QStringLiteral("device") << QStringLiteral("Host is down");
    QTest::newRow("permission") << QStringLiteral("permission") << GPSBluetoothLink::tr("Bluetooth permission was denied");
}

void GPSReceiverBluetoothTest::_openIsRefused()
{
    QFETCH(QString, refusal);
    QFETCH(QString, reason);
    ScriptedBluetooth bluetooth;
    bluetooth.permitted = refusal != QStringLiteral("permission");
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    GPSReceiver receiver(nullptr, nullptr, {.bluetooth = &side});
    receiver.setConfiguration(bluetoothConfiguration());
    expectLogMessage(kReceiverLog, QtWarningMsg, QRegularExpression(QStringLiteral("Failed to open GPS receiver transport:.*%1").arg(reason)));
    QVERIFY(receiver.connectReceiver());
    if (bluetooth.permitted) {
        QTRY_VERIFY_WITH_TIMEOUT(bluetooth.worker() && bluetooth.asked().connects == 1, TestTimeout::mediumMs());
        bluetooth.worker()->refuse(reason);
    }
    QTRY_VERIFY_WITH_TIMEOUT(!receiver.hasReceiver(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    // A receiver that could not be opened was never connected, and the reason is the link's.
    const QString message = bluetooth.permitted
        ? GPSReceiver::tr("Failed to open the receiver: %1.").arg(reason)
        : GPSReceiver::tr("%1. Allow access in system settings, then select Connect.").arg(reason);
    QCOMPARE(receiver.errorMessage(), message);
    QVERIFY(!receiver.facts()->telemetryAvailable());
    if (bluetooth.permitted) {
        // The worker's search for another service on the device is stopped.
        QTRY_VERIFY_WITH_TIMEOUT(bluetooth.workers.last().isNull(), TestTimeout::mediumMs());
        QCOMPARE(bluetooth.asked().disconnects.load(), 1);
    } else {
        // Without the permission no connection is asked for.
        QVERIFY(bluetooth.workers.isEmpty());
    }
}

void GPSReceiverBluetoothTest::_permissionDenialPausesRetry_data()
{
    QTest::addColumn<bool>("reconnecting");
    QTest::newRow("startup") << false;
    QTest::newRow("after-link-loss") << true;
}

void GPSReceiverBluetoothTest::_permissionDenialPausesRetry()
{
    QFETCH(bool, reconnecting);
    ManualScheduler scheduler;
    ScriptedBluetooth bluetooth;
    bluetooth.onConnect = [](ScriptedBluetoothWorker* worker) { worker->accept(); };
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    GPSReceiver receiver(nullptr, &scheduler, {.bluetooth = &side});
    receiver.setConfiguration(bluetoothConfiguration(true));

    if (reconnecting) {
        receiver.tick();
        QTRY_VERIFY_WITH_TIMEOUT(receiver.facts()->telemetryAvailable(), TestTimeout::mediumMs());
        expectLogMessage(kPassiveLog, QtWarningMsg, QRegularExpression(QStringLiteral("Receiver read failed")));
        expectLogMessage(kReceiverLog, QtWarningMsg, QRegularExpression(QStringLiteral("session ended")));
        bluetooth.worker()->lose(QStringLiteral("Link lost"));
        QTRY_VERIFY_WITH_TIMEOUT(receiver.reconnecting() && !bluetooth.worker(), TestTimeout::mediumMs());
        verifyExpectedLogMessage();
        verifyExpectedLogMessage();
        QVERIFY(scheduler.advanceBy(1s));
    }

    bluetooth.permitted = false;
    expectLogMessage(kReceiverLog, QtWarningMsg, QRegularExpression(QStringLiteral("Failed to open GPS receiver transport:.*permission was denied")));
    receiver.tick();
    QTRY_VERIFY_WITH_TIMEOUT(!receiver.hasReceiver(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QVERIFY(!receiver.reconnecting());
    QVERIFY(receiver.configuration().autoConnect);
    QVERIFY(receiver.errorMessage().contains(QStringLiteral("system settings")));
    const int previousConnections = reconnecting ? 1 : 0;
    QCOMPARE(bluetooth.records.size(), previousConnections);
    const QBluetoothAddress address(receiver.configuration().bluetoothAddress);
    QTRY_VERIFY_WITH_TIMEOUT(!BluetoothDeviceReservation::inUse(address), TestTimeout::mediumMs());

    bluetooth.permitted = true;
    QVERIFY(scheduler.advanceBy(60s));
    receiver.tick();
    QVERIFY(!receiver.hasReceiver());
    QVERIFY(receiver.canConnect());
    QVERIFY(receiver.connectReceiver());
    QTRY_VERIFY_WITH_TIMEOUT(receiver.facts()->telemetryAvailable(), TestTimeout::mediumMs());
    QCOMPARE(bluetooth.records.size(), previousConnections + 1);
    QVERIFY(receiver.errorMessage().isEmpty());
    receiver.disconnectReceiver();
}

void GPSReceiverBluetoothTest::_savedDeviceReconnects()
{
    ManualScheduler scheduler;
    ScriptedBluetooth bluetooth;
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    GPSReceiver receiver(nullptr, &scheduler, {.bluetooth = &side});
    receiver.setConfiguration(bluetoothConfiguration(true));
    const auto waitForAttempt = [&](qsizetype attempt) {
        QTRY_COMPARE_WITH_TIMEOUT(bluetooth.records.size(), attempt, TestTimeout::mediumMs());
        QTRY_VERIFY_WITH_TIMEOUT(bluetooth.worker() && bluetooth.asked().connects == 1, TestTimeout::mediumMs());
    };
    const auto waitForRetry = [&](const QString& message) {
        // Closing a session releases the Bluetooth device asynchronously. Let that finish before advancing the retry clock.
        QTRY_VERIFY_WITH_TIMEOUT(!receiver.hasReceiver() && !bluetooth.worker(), TestTimeout::mediumMs());
        QVERIFY(receiver.reconnecting());
        QCOMPARE(receiver.errorMessage(), message);
    };

    // A saved device is connected at startup, as a saved address is.
    receiver.tick();
    QVERIFY(receiver.hasReceiver());
    QVERIFY_NO_FAILURE(waitForAttempt(1));

    // A device that cannot be opened is tried again after a delay.
    const QString down = QStringLiteral("Host is down");
    expectLogMessage(kReceiverLog, QtWarningMsg, QRegularExpression(QStringLiteral("session ended")));
    bluetooth.worker()->refuse(down);
    QVERIFY_NO_FAILURE(waitForRetry(GPSReceiver::tr("Failed to open the receiver: %1. Reconnecting automatically.").arg(down)));
    verifyExpectedLogMessage();
    receiver.tick();
    QCOMPARE(bluetooth.records.size(), 1);
    QVERIFY(scheduler.advanceBy(1s));
    receiver.tick();
    QVERIFY(receiver.hasReceiver());
    QVERIFY_NO_FAILURE(waitForAttempt(2));
    bluetooth.worker()->accept();
    QTRY_VERIFY_WITH_TIMEOUT(receiver.facts()->telemetryAvailable(), TestTimeout::mediumMs());

    // So is one whose link is lost: by the receiver's connection policy, with a new connection each time.
    const QString lost = QStringLiteral("The remote host closed the connection");
    expectLogMessage(kPassiveLog, QtWarningMsg, QRegularExpression(QStringLiteral("Receiver read failed")));
    expectLogMessage(kReceiverLog, QtWarningMsg, QRegularExpression(QStringLiteral("session ended")));
    bluetooth.worker()->lose(lost);
    QVERIFY_NO_FAILURE(waitForRetry(GPSReceiver::tr("Receiver connection lost: %1. Reconnecting automatically.").arg(lost)));
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QVERIFY(scheduler.advanceBy(1s));
    receiver.tick();
    QVERIFY_NO_FAILURE(waitForAttempt(3));
    for (const auto& record : std::as_const(bluetooth.records)) {
        QCOMPARE(record->connects.load(), 1);
    }

    // Disconnect pauses that.
    receiver.disconnectReceiver();
    QVERIFY(!receiver.reconnecting());
    QVERIFY(scheduler.advanceBy(60s));
    receiver.tick();
    QCOMPARE(bluetooth.records.size(), 3);
    receiver.shutdown();
}

void GPSReceiverBluetoothTest::_disconnectEndsLink_data()
{
    QTest::addColumn<bool>("connected");
    // The session still waits for its link, which a Bluetooth stack can take long to refuse.
    QTest::newRow("connecting") << false;
    QTest::newRow("connected") << true;
}

void GPSReceiverBluetoothTest::_disconnectEndsLink()
{
    QFETCH(bool, connected);
    ScriptedBluetooth bluetooth;
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    GPSReceiver receiver(nullptr, nullptr, {.bluetooth = &side});
    receiver.setConfiguration(bluetoothConfiguration());
    QVERIFY(receiver.connectReceiver());
    QTRY_VERIFY_WITH_TIMEOUT(bluetooth.worker() && bluetooth.asked().connects == 1, TestTimeout::mediumMs());
    if (connected) {
        bluetooth.worker()->accept();
        QTRY_VERIFY_WITH_TIMEOUT(receiver.facts()->telemetryAvailable(), TestTimeout::mediumMs());
    }

    receiver.disconnectReceiver();
    QVERIFY(!receiver.hasReceiver());
    QVERIFY(receiver.errorMessage().isEmpty());
    // The stop ends the session's wait at once. With the session, the device is disconnected and its worker goes.
    QTRY_VERIFY_WITH_TIMEOUT(bluetooth.workers.last().isNull(), TestTimeout::mediumMs());
    QCOMPARE(bluetooth.asked().disconnects.load(), 1);
    QVERIFY(receiver.errorMessage().isEmpty());
}

void GPSReceiverBluetoothTest::_positionSetupWaitsForRelease()
{
    ScriptedBluetooth bluetooth;
    bluetooth.workerThread = true;
    bluetooth.onConnect = [](ScriptedBluetoothWorker* worker) { worker->accept(); };
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    GPSReceiver receiver(nullptr, nullptr, {.bluetooth = &side});
    receiver.setConfiguration(bluetoothConfiguration());
    QVERIFY(receiver.connectReceiver());
    QTRY_VERIFY_WITH_TIMEOUT(receiver.facts()->telemetryAvailable(), TestTimeout::mediumMs());
    receiver.facts()->fixType()->setRawValue(static_cast<int>(GPSFixQuality::Static));

    // The old session ends while its Bluetooth worker is still busy, which keeps the device taken.
    QSemaphore busy;
    const auto finish = qScopeGuard([&] { busy.release(); });
    QMetaObject::invokeMethod(bluetooth.worker(), [&] { busy.acquire(); });
    const QPointer<GPSReceiverWorker> session = receiver.findChild<GPSReceiverWorker*>();
    QVERIFY(session);
    QVERIFY(receiver.setUpPosition());
    QTRY_VERIFY_WITH_TIMEOUT(!session, TestTimeout::mediumMs());
    QCoreApplication::processEvents();
    QCOMPARE(bluetooth.records.size(), 1);
    QCOMPARE(receiver.errorMessage(), QString());

    // The new connection stays pending.
    bluetooth.onConnect = {};
    busy.release();
    QTRY_COMPARE_WITH_TIMEOUT(bluetooth.records.size(), 2, TestTimeout::mediumMs());
    QVERIFY(receiver.hasReceiver());
}

void GPSReceiverBluetoothTest::_baseAndPositionReceivers_data()
{
    QTest::addColumn<bool>("baseStopsFirst");
    QTest::newRow("disconnect-base") << true;
    QTest::newRow("disconnect-position") << false;
}

void GPSReceiverBluetoothTest::_baseAndPositionReceivers()
{
    QFETCH(bool, baseStopsFirst);
    auto configuration = bluetoothConfiguration();
    configuration.receiverRole = RTKSettings::ConfiguredBase;
    configuration.baseReceiverManufacturer = gpsReceiverManufacturerForType(GPSType::ublox);
    auto passive = bluetoothConfiguration();
    passive.bluetoothAddress = QStringLiteral("00:11:22:AA:BB:DD");
    QPointer<ScriptedBluetoothWorker> baseWorker;
    QPointer<ScriptedBluetoothWorker> positionWorker;
    GPSTestClock clock;
    UBXReceiverModel model(UBXReceiverModel::Receiver::F9P, clock);
    ScriptedReceiver device(GPSCancelSource{}, &model);
    device.setFixedBaudrate(GPSTransport::BRIDGE_BAUDRATE);
    ScriptedBluetooth bluetooth;
    bluetooth.onConnect = [&](ScriptedBluetoothWorker* worker) {
        if (worker->record->device.address() == QBluetoothAddress(passive.bluetoothAddress)) {
            positionWorker = worker;
            worker->accept();
            return;
        }
        QCOMPARE(worker->record->device.address(), QBluetoothAddress(configuration.bluetoothAddress));
        baseWorker = worker;
        worker->onWrite = [&, worker](const QByteArray& data) {
            const auto result = device.write(data, QDeadlineTimer(1000));
            QCOMPARE(result.status, GPSWriteStatus::Completed);
            worker->sent(data);
            while (device.hasQueuedReadData()) {
                std::array<uint8_t, 1024> buffer;
                const auto reply = device.read(buffer, 0ms);
                QCOMPARE(reply.status, GPSReadStatus::Data);
                worker->receive(QByteArray(reinterpret_cast<const char*>(buffer.data()), reply.bytesRead));
            }
        };
        worker->accept();
    };
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    GPSReceiver base(nullptr, nullptr, {.bluetooth = &side});
    GPSReceiver position(nullptr, nullptr, {.positionOnly = true, .bluetooth = &side});
    base.setOtherReceiver(&position);
    position.setOtherReceiver(&base);
    base.setConfiguration(configuration);
    position.setConfiguration(passive);
    QVERIFY(base.connectReceiver());
    QVERIFY(position.connectReceiver());
    QTRY_VERIFY_WITH_TIMEOUT(base.facts()->telemetryAvailable() || !base.hasReceiver(), TestTimeout::longMs());
    QVERIFY2(base.hasReceiver(), qPrintable(base.errorMessage()));
    QTRY_VERIFY_WITH_TIMEOUT(position.facts()->telemetryAvailable(), TestTimeout::mediumMs());
    QVERIFY(baseWorker && positionWorker);
    QCOMPARE(bluetooth.records.size(), 2);
    QVERIFY(!baseWorker->record->written.isEmpty());
    QCOMPARE(model.timeMode, 1U);
    QVERIFY(!position.acceptedPositionObservation(GPSObservation::PositionUse::GroundStation));

    if (baseStopsFirst) {
        base.disconnectReceiver();
        QTRY_VERIFY_WITH_TIMEOUT(!baseWorker, TestTimeout::mediumMs());
        QVERIFY(positionWorker && position.facts()->telemetryAvailable());
    }
    const QByteArray recording = dataFile(FIXTURE_DIR, QStringLiteral("navigation.ubx"));
    QVERIFY(!recording.isEmpty());
    positionWorker->receive(recording);
    QTRY_VERIFY_WITH_TIMEOUT(position.acceptedPositionObservation(GPSObservation::PositionUse::GroundStation), TestTimeout::mediumMs());
    QVERIFY(positionWorker->record->written.isEmpty());
    position.disconnectReceiver();
    QTRY_VERIFY_WITH_TIMEOUT(!positionWorker, TestTimeout::mediumMs());
    if (!baseStopsFirst) {
        QVERIFY(baseWorker && base.facts()->telemetryAvailable());
        base.disconnectReceiver();
        QTRY_VERIFY_WITH_TIMEOUT(!baseWorker, TestTimeout::mediumMs());
    }
    for (const auto& record : std::as_const(bluetooth.records)) {
        QCOMPARE(record->disconnects.load(), 1);
    }
    QVERIFY(!BluetoothDeviceReservation::inUse(QBluetoothAddress(configuration.bluetoothAddress)));
    QVERIFY(!BluetoothDeviceReservation::inUse(QBluetoothAddress(passive.bluetoothAddress)));
}

void GPSReceiverBluetoothTest::_invalidSelection_data()
{
    QTest::addColumn<bool>("supported");
    QTest::addColumn<QString>("address");
    QTest::newRow("unsupported") << false << QStringLiteral("00:11:22:AA:BB:CC");
    QTest::newRow("missing") << true << QString();
    QTest::newRow("null") << true << QStringLiteral("00:00:00:00:00:00");
    QTest::newRow("malformed") << true << QStringLiteral("01:02:03:04:05:ZY");
}

void GPSReceiverBluetoothTest::_invalidSelection()
{
    QFETCH(bool, supported);
    QFETCH(QString, address);
    ScriptedBluetooth bluetooth;
    bluetooth.supported = supported;
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    GPSReceiver receiver(nullptr, nullptr, {.bluetooth = &side});
    auto config = bluetoothConfiguration(true);
    config.bluetoothAddress = address;
    config.tcpHost = QStringLiteral("saved.test");
    config.tcpPort = 2101;
    receiver.setConfiguration(config);
    QCOMPARE(receiver.effectiveConnectionType(), RTKSettings::Bluetooth);
    QCOMPARE(receiver.connectionSupported(), supported);
    QVERIFY(!receiver.canConnect());
    receiver.tick();
    QVERIFY(!receiver.hasReceiver());
    QVERIFY(!receiver.reconnecting());
    QVERIFY(!receiver.connectReceiver());
    QVERIFY(!receiver.errorMessage().isEmpty());
    QVERIFY(bluetooth.records.isEmpty());
    QVERIFY(!bluetooth.discovery);
}

void GPSReceiverBluetoothTest::_invalidBaseDoesNotReserveDevice()
{
    ScriptedBluetooth bluetooth;
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    ScriptedGPSReceiver base(nullptr, {.bluetooth = &side});
    auto config = bluetoothConfiguration();
    config.receiverRole = RTKSettings::ConfiguredBase;
    config.baseReceiverManufacturer = gpsReceiverManufacturerForType(GPSType::ublox);
    config.base = surveyInBase(0, 180s);
    base.receiver.setConfiguration(config);
    QVERIFY(!base.receiver.connectReceiver());
    QVERIFY(!base.receiver.errorMessage().isEmpty());
    QVERIFY(!BluetoothDeviceReservation::inUse(QBluetoothAddress(config.bluetoothAddress)));
    QVERIFY(side.findChildren<GPSBluetoothLink*>().isEmpty());

    // The corrected configuration must work immediately, before any deferred deletion.
    config.base = surveyInBase(2, 180s);
    base.receiver.setConfiguration(config);
    QVERIFY(base.receiver.connectReceiver());
    base.receiver.disconnectReceiver();
    base.workers.finishRetired();
    QTRY_VERIFY_WITH_TIMEOUT(!BluetoothDeviceReservation::inUse(QBluetoothAddress(config.bluetoothAddress)), TestTimeout::mediumMs());
}

void GPSReceiverBluetoothTest::_vehicleReservation()
{
    ScriptedBluetooth bluetooth;
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    GPSReceiver receiver(nullptr, nullptr, {.bluetooth = &side});
    auto config = bluetoothConfiguration();
    const QBluetoothAddress address(config.bluetoothAddress);
    receiver.setConfiguration(config);
    auto vehicle = BluetoothDeviceReservation::acquire(address);
    QVERIFY(vehicle);
    QVERIFY(!receiver.connectReceiver());
    QVERIFY(receiver.errorMessage().contains(QStringLiteral("in use")));
    QVERIFY(bluetooth.records.isEmpty());

    vehicle.reset();
    QVERIFY(receiver.connectReceiver());
    // The address is claimed before permission or connection events are delivered.
    QVERIFY(!BluetoothDeviceReservation::acquire(address));
    QTRY_VERIFY_WITH_TIMEOUT(bluetooth.worker(), TestTimeout::mediumMs());
    bluetooth.worker()->accept();
    QTRY_VERIFY_WITH_TIMEOUT(receiver.facts()->telemetryAvailable(), TestTimeout::mediumMs());
    config.bluetoothAddress = QStringLiteral("00:11:22:AA:BB:DD");
    receiver.setConfiguration(config);
    QVERIFY(BluetoothDeviceReservation::acquire(QBluetoothAddress(config.bluetoothAddress)));
    QVERIFY(!BluetoothDeviceReservation::acquire(address));
    receiver.disconnectReceiver();
    QVERIFY(!BluetoothDeviceReservation::acquire(address));
    QTRY_VERIFY_WITH_TIMEOUT(!bluetooth.worker(), TestTimeout::mediumMs());
    QVERIFY(BluetoothDeviceReservation::acquire(address));
}

void GPSReceiverBluetoothTest::_sharedDevice()
{
    ScriptedBluetooth bluetooth;
    GPSReceiverBluetooth side(nullptr, bluetooth.platform());
    ScriptedGPSReceiver main(nullptr, {.bluetooth = &side});
    ScriptedGPSReceiver position(nullptr, {.positionOnly = true, .bluetooth = &side});
    main.receiver.setOtherReceiver(&position.receiver);
    position.receiver.setOtherReceiver(&main.receiver);
    auto config = bluetoothConfiguration(true);
    position.receiver.setConfiguration(config);
    auto base = bluetoothConfiguration();
    base.receiverRole = RTKSettings::ConfiguredBase;
    base.baseReceiverManufacturer = gpsReceiverManufacturerForType(GPSType::ublox);
    base.bluetoothName = QStringLiteral("Renamed");
    main.receiver.setConfiguration(base);
    // The enabled position receiver reserves its device even while it is waiting to reconnect.
    QVERIFY(!main.receiver.connectReceiver());
    QVERIFY(position.receiver.connectReceiver());
    QCOMPARE(position.workers.current()->type(), GPSType::passive);
    config.bluetoothAddress = QStringLiteral("00:11:22:AA:BB:DD");
    position.receiver.setConfiguration(config);
    // Until disconnect, it is the active device that is occupied.
    QVERIFY(!main.receiver.connectReceiver());
    position.receiver.disconnectReceiver();
    // The session has retired but its worker still owns the device.
    QVERIFY(!main.receiver.connectReceiver());
    position.workers.finishRetired();
    QTRY_VERIFY_WITH_TIMEOUT(!BluetoothDeviceReservation::inUse(QBluetoothAddress(base.bluetoothAddress)), TestTimeout::mediumMs());
    QVERIFY(main.receiver.connectReceiver());
    QCOMPARE(main.workers.current()->capturedConfig().baudRate, GPSTransport::BRIDGE_BAUDRATE);
    QVERIFY(position.receiver.connectReceiver());
    position.receiver.disconnectReceiver();
    position.receiver.setConfiguration(bluetoothConfiguration());
    QVERIFY(!position.receiver.connectReceiver());
    QVERIFY(!bluetooth.discovery);
}

UT_REGISTER_TEST(GPSReceiverBluetoothTest)
