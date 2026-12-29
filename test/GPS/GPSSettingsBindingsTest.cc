#include "GPSSettingsBindingsTest.h"

#include <algorithm>
#include <chrono>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QMetaProperty>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QSettings>
#include <QtTest/QSignalSpy>

#include "Fact.h"
#include "FactMetaData.h"
#include "Fixtures/RAIIFixtures.h"
#include "GPSCorrectionSettings.h"
#include "GPSReceiver.h"
#include "GPSReceiverDescriptor.h"
#include "GPSReceiverFactGroup.h"
#include "GPSReceiverMemory.h"
#include "GPSReceiverMessages.h"
#include "GPSSettingsBindings.h"
#include "GPSTransport.h"
#include "ManualScheduler.h"
#include "NTRIP/Support/MockNTRIPTransport.h"
#include "NTRIP/Support/NTRIPTestBase.h"
#include "NTRIPManager.h"
#include "NTRIPSettings.h"
#include "PositionReceiverSettings.h"
#include "Protocols/Support/ProtocolTestPackets.h"
#include "QGCFileHelper.h"
#include "RTKSettings.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"
#include "SettingsManager.h"
#include "Support/GPSTestHelpers.h"

using namespace std::chrono_literals;
using namespace GPSTest;

void GPSSettingsBindingsTest::_baseReceiverManufacturers()
{
    // The settings select each base family by its manufacturer ID; passive input is a role, not a manufacturer.
    QObject owner;
    const auto settings = FactMetaData::createMapFromJsonFile(QStringLiteral(":/json/RTK.SettingsGroup.json"), &owner);
    const FactMetaData* selectable = settings.value(QStringLiteral("baseReceiverManufacturers"));
    QVERIFY(selectable);
    QList<int> offered;
    for (const QVariant& value : selectable->enumValues()) {
        offered.append(value.toInt());
    }
    QList<int> bases{GPS_AUTOMATIC_MANUFACTURER};
    for (const auto& descriptor : gpsReceiverDescriptors()) {
        if (descriptor.capabilities.rtkBase) {
            bases.append(descriptor.manufacturerId);
        }
    }
    std::ranges::sort(offered);
    std::ranges::sort(bases);
    QCOMPARE(offered, bases);
}

void GPSSettingsBindingsTest::_capabilitiesFor_data()
{
    QTest::addColumn<int>("manufacturer");
    QTest::addColumn<bool>("rtkBase");
    QTest::addColumn<bool>("receiverAveraging");
    QTest::addColumn<bool>("surveyIn");
    // Saved baseReceiverManufacturers values.
    QTest::newRow("automatic") << 0 << true << true << true;
    QTest::newRow("trimble") << 1 << true << false << true;
    QTest::newRow("septentrio") << 2 << true << false << true;
    QTest::newRow("femtomes") << 3 << true << false << true;
    QTest::newRow("ublox") << 4 << true << false << true;
    QTest::newRow("unicore") << 5 << true << true << false;
    QTest::newRow("quectel") << 6 << true << false << true;
    QTest::newRow("passive") << kPassiveManufacturer << false << false << false;
    QTest::newRow("invalid") << 99 << false << false << false;
}

void GPSSettingsBindingsTest::_capabilitiesFor()
{
    QFETCH(int, manufacturer);
    QFETCH(bool, rtkBase);
    QFETCH(bool, receiverAveraging);
    QFETCH(bool, surveyIn);
    GPSReceiver receiver;
    // The passive family is selected by role, so a passive receiver's manufacturer does not matter.
    const bool passive = manufacturer == kPassiveManufacturer;
    const auto caps = receiver.capabilitiesFor(passive ? RTKSettings::Passive : RTKSettings::ConfiguredBase, manufacturer);
    QCOMPARE(caps.passive, passive);
    QCOMPARE(caps.rtkBase, rtkBase);
    QCOMPARE(caps.receiverAveraging, receiverAveraging);
    QCOMPARE(caps.surveyIn, surveyIn);
}

void GPSSettingsBindingsTest::_receiverSettingsMapping_data()
{
    QTest::addColumn<int>("manufacturer");
    QTest::addColumn<int>("baseMode");
    QTest::addColumn<bool>("accepted");
    // Each family's modes and limits are GPSBaseStationSettingsTest's; these rows show the receiver applies them.
    QTest::newRow("ublox-survey-in") << 4 << 0 << true;
    QTest::newRow("unicore-needs-explicit-mode") << 5 << 0 << false;
    // Automatic accepts what any family supports; the detected family's support is checked on the worker.
    for (const int mode : {0, 1, 2}) {
        QTest::addRow("automatic-mode-%d", mode) << 0 << mode << true;
    }
}

void GPSSettingsBindingsTest::_receiverSettingsMapping()
{
    QFETCH(int, manufacturer);
    QFETCH(int, baseMode);
    QFETCH(bool, accepted);
    RTKSettings settings;
    settings.receiverRole()->setRawValue(RTKSettings::ConfiguredBase);
    settings.baseReceiverManufacturers()->setRawValue(manufacturer);
    settings.connectionType()->setRawValue(RTKSettings::Tcp);
    settings.tcpHost()->setRawValue(QStringLiteral("rtk.test"));
    settings.tcpPort()->setRawValue(2101);
    settings.autoConnect()->setRawValue(false);
    settings.useFixedBasePosition()->setRawValue(baseMode);
    settings.fixedBasePositionLatitude()->setRawValue(47.5);
    settings.fixedBasePositionLongitude()->setRawValue(8.25);
    settings.fixedBasePositionAltitude()->setRawValue(512.0);
    settings.fixedBaseAntennaHeight()->setRawValue(1.25);
    settings.fixedBasePositionAccuracy()->setRawValue(1.5);
    settings.surveyInAccuracyLimit()->setRawValue(1.75);
    settings.surveyInMinObservationDuration()->setRawValue(195);
    settings.receiverAveragingDuration()->setRawValue(321);
    settings.compactRtcmCorrections()->setRawValue(true);
    const auto type = gpsReceiverTypeForManufacturer(manufacturer);
    QVERIFY(type);
    ScriptedGPSReceiver harness;
    auto& receiver = harness.receiver;
    GPSSettingsBindings::bindReceiver(&settings, &receiver);
    QCOMPARE(receiver.connectReceiver(), accepted);
    QCOMPARE(receiver.hasReceiver(), accepted);
    QCOMPARE(receiver.errorMessage().isEmpty(), accepted);
    if (!accepted) {
        // A rejected configuration never creates a worker, so no transport is opened.
        QCOMPARE(harness.workers.count(), 0);
        return;
    }
    const auto& config = harness.workers.current()->capturedConfig();
    QCOMPARE(config.baudRate, uint32_t(GPSTransport::BRIDGE_BAUDRATE));
    QVERIFY(!config.allowPersistentChanges);
    const GPSBaseStationConfig::Mode expected = baseMode == 1
        ? GPSBaseStationConfig::Mode{GPSBaseStationConfig::Fixed{.position = {.latitudeDegrees = 47.5, .longitudeDegrees = 8.25, .altitudeMeters = 513.25}, .accuracyMeters = 1.5f}}
        : baseMode == 2 ? GPSBaseStationConfig::Mode{GPSBaseStationConfig::ReceiverAveraging{.maximumDuration = 321s}}
                        : GPSBaseStationConfig::Mode{GPSBaseStationConfig::SurveyIn{.accuracyMeters = 1.75, .duration = 195s}};
    QVERIFY(config.base.mode == expected);
    // Automatic keeps the compact MSM4 option until detection, which falls back to MSM7 on receivers without it.
    QVERIFY(config.base.compactObservations);
}

void GPSSettingsBindingsTest::_configurationDiagnosticRetained_data()
{
    QTest::addColumn<QString>("session");
    QTest::addColumn<GPSConnectionError>("error");
    QTest::addColumn<QString>("detail");
    QTest::addColumn<QString>("expected");

    const struct
    {
        const char* name;
        GPSConnectionError error;
        QString detail;
    } cases[] = {
        {"provisioning-mismatch", GPSConnectionError::ConfigFailed, QStringLiteral("Requested base settings differ from receiver readback.")},
        {"possibly-persisted", GPSConnectionError::ConfigFailed, QStringLiteral("Settings may have been saved, but reconnect failed.")},
        {"empty-fallback", GPSConnectionError::ConfigFailed, QString()},
        // A manual connection reports a refusal like any failure, but no retry can get past it.
        {"consent-refused", GPSConnectionError::ConsentRequired, QStringLiteral("LG290P role mismatch: save the requested base role externally")},
    };

    for (const auto& [name, error, detail] : cases) {
        const QString reported = detail.isEmpty()
            ? GPSReceiver::tr("Receiver configuration failed. Check the receiver type, baud rate, and base mode.")
            : GPSReceiver::tr("Receiver configuration failed: %1").arg(detail);
        // Only a connection that reached the receiver is retried, as Connect automatically is on by default.
        const QString retried = error == GPSConnectionError::ConsentRequired ? GPSReceiverMessages::consentRefused(detail, GPSType::quectel)
            : detail.isEmpty()                                               ? GPSReceiver::tr("Receiver configuration failed. Reconnecting automatically.")
                                                                             : GPSReceiver::tr("Receiver configuration failed: %1. Reconnecting automatically.").arg(detail);
        QTest::addRow("first-attempt-%s", name) << QStringLiteral("first-attempt") << error << detail << reported;
        QTest::addRow("reconnecting-%s", name) << QStringLiteral("reconnecting") << error << detail << retried;
    }
}

void GPSSettingsBindingsTest::_configurationDiagnosticRetained()
{
    QFETCH(QString, session);
    QFETCH(GPSConnectionError, error);
    QFETCH(QString, detail);
    QFETCH(QString, expected);
    const bool reconnecting = session == QStringLiteral("reconnecting");
    ScriptedGPSReceiver harness;
    auto& receiver = harness.receiver;
    auto configuration = receiverConfiguration(gpsReceiverManufacturerForType(GPSType::quectel));
    useTcp(configuration);
    receiver.setConfiguration(configuration);
    receiver.setPersistentChangesAllowed(true);
    QVERIFY(receiver.connectReceiver());
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    if (reconnecting) {
        worker->ready();
    }
    receiver.setConnectionError(QStringLiteral("An earlier configuration error"));
    QSignalSpy messages(&receiver, &GPSReceiver::errorMessageChanged);
    const bool retrying = reconnecting && error != GPSConnectionError::ConsentRequired;
    expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg,
                     QRegularExpression(retrying ? QStringLiteral("GPS receiver session ended") : QStringLiteral("GPS receiver did not accept configuration")));
    worker->fail(error, detail);
    verifyExpectedLogMessage();
    QCOMPARE(messages.size(), 1);
    QVERIFY(!receiver.facts()->telemetryAvailable());
    QCOMPARE(receiver.reconnecting(), retrying);
    QCOMPARE(receiver.errorMessage(), expected);
}

void GPSSettingsBindingsTest::_receiverSettingsBinding()
{
    RTKSettings settings;
    GPSReceiver receiver;
    GPSSettingsBindings::bindReceiver(&settings, &receiver);

    settings.connectionType()->setRawValue(RTKSettings::Tcp);
    settings.tcpHost()->setRawValue(QStringLiteral("rtk.example"));
    settings.tcpPort()->setRawValue(2101);
    settings.serialDevice()->setRawValue(QStringLiteral("/test/receiver"));
    settings.serialBaudRate()->setRawValue(230400);
    settings.bluetoothName()->setRawValue(QStringLiteral("Survey receiver"));
    settings.bluetoothAddress()->setRawValue(QStringLiteral(" 00:11:22:aa:bb:cc "));
    settings.useFixedBasePosition()->setRawValue(1);
    settings.fixedBasePositionLatitude()->setRawValue(47.5);
    settings.autoConnect()->setRawValue(true);

    const auto& configuration = receiver.configuration();
    QCOMPARE(configuration.connectionType, RTKSettings::Tcp);
    QCOMPARE(configuration.tcpHost, QStringLiteral("rtk.example"));
    QCOMPARE(configuration.tcpPort, 2101U);
    QCOMPARE(configuration.serialDevice, QStringLiteral("/test/receiver"));
    QCOMPARE(configuration.serialBaudRate, 230400U);
    QCOMPARE(configuration.bluetoothName, QStringLiteral("Survey receiver"));
    QCOMPARE(configuration.bluetoothAddress, QStringLiteral("00:11:22:AA:BB:CC"));
    const auto* fixed = std::get_if<GPSBaseStationConfig::Fixed>(&configuration.base.mode);
    QVERIFY(fixed);
    QCOMPARE(fixed->position.latitudeDegrees, 47.5);
    QVERIFY(configuration.autoConnect);

    // Disconnect only pauses automatic connection; the setting is the user's.
    receiver.disconnectReceiver();
    QVERIFY(settings.autoConnect()->rawValue().toBool());

    // Nothing writes the saved manufacturer, even when another family is detected.
    settings.baseReceiverManufacturers()->setRawValue(GPS_AUTOMATIC_MANUFACTURER);
    ScriptedReceiverWorkerFactory workers;
    receiver.setWorkerFactory(workers.workerFactory());
    QVERIFY(receiver.connectReceiver());
    workers.current()->detected(GPSType::ublox);
    QCOMPARE(receiver._activeManufacturer(), gpsReceiverManufacturerForType(GPSType::ublox));
    QCOMPARE(settings.baseReceiverManufacturers()->rawValue().toInt(), GPS_AUTOMATIC_MANUFACTURER);
}

#ifndef QGC_NO_SERIAL_LINK
void GPSSettingsBindingsTest::_connectedSerialDeviceTakesPersistentName_data()
{
    QTest::addColumn<QString>("saved");
    QTest::addColumn<QString>("nameWhenConnected");
    QTest::addColumn<QString>("nameOnceOpen");
    QTest::addColumn<bool>("twin");
    QTest::addColumn<QString>("expected");
    const QString location = QStringLiteral("/test/usb/001/004");
    const QString stableName = QStringLiteral("usb:1546:01a9:R1");
    // An older build saved the system location.
    QTest::newRow("stable-name-listed") << location << stableName << stableName << false << stableName;
    // Android gives a port its stable name once the user has let QGC open the device, which connecting asks for.
    QTest::newRow("stable-name-once-open") << location << QString() << stableName << false << stableName;
    QTest::newRow("no-stable-name") << location << QString() << QString() << false << location;
    // A stable name that another listed port shares finds neither, so the system location stays.
    QTest::newRow("shared-stable-name") << location << stableName << stableName << true << location;
    // A receiver that discovery found is not saved: discovery finds it again wherever it is plugged in.
    QTest::newRow("discovered") << QString() << stableName << stableName << false << QString();
}

void GPSSettingsBindingsTest::_connectedSerialDeviceTakesPersistentName()
{
    QFETCH(QString, saved);
    QFETCH(QString, nameWhenConnected);
    QFETCH(QString, nameOnceOpen);
    QFETCH(bool, twin);
    QFETCH(QString, expected);
    const QString location = QStringLiteral("/test/usb/001/004");
    const bool discovered = saved.isEmpty();
    RTKSettings settings;
    settings.receiverRole()->setRawValue(RTKSettings::ConfiguredBase);
    settings.baseReceiverManufacturers()->setRawValue(gpsReceiverManufacturerForType(GPSType::ublox));
    settings.connectionType()->setRawValue(RTKSettings::Serial);
    settings.serialDevice()->setRawValue(saved);
    settings.autoConnect()->setRawValue(discovered);
    const auto listed = [&location, twin](const QString& stableName) {
        SerialPortManager::Port port = rtkPort(location);
        port.stableName = stableName;
        QList<SerialPortManager::Port> ports{port};
        if (twin) {
            ports.append(usbPort(QStringLiteral("/test/usb/001/005"), stableName));
        }
        return ports;
    };
    ManualScheduler scheduler;
    TestSerialPorts serial(listed(nameWhenConnected));
    ScriptedGPSReceiver harness(&scheduler, {.serialPorts = &serial.manager});
    GPSReceiver& receiver = harness.receiver;
    GPSSettingsBindings::bindReceiver(&settings, &receiver);

    if (discovered) {
        receiver.tick();
        QVERIFY(scheduler.advanceBy(SerialPortManager::NEW_PORT_SETTLE_DELAY));
        receiver.tick();
    } else {
        QVERIFY(receiver.connectReceiver());
    }
    QCOMPARE(harness.workers.count(), 1);
    // Not before the receiver has answered on the port: the system location may be another device's by now.
    serial.manager.rescan();
    QCOMPARE(settings.serialDevice()->rawValue().toString(), saved);
    harness.workers.current()->ready();
    if (nameOnceOpen != nameWhenConnected) {
        serial.plug(listed(nameOnceOpen));
    }

    // The setting takes the name that finds the port again, and the picker's entry with it, while the connection
    // goes on as it is.
    QCOMPARE(settings.serialDevice()->rawValue().toString(), expected);
    QCOMPARE(receiver.configuration().serialDevice, expected);
    QCOMPARE(receiver.serialPortEntries().value(0).value, serial.manager.persistentName(location));
    QVERIFY(receiver.facts()->telemetryAvailable());
    QCOMPARE(harness.workers.count(), 1);
}

void GPSSettingsBindingsTest::_positionReceiverKeepsActiveSerialDevice()
{
    const QString first = QStringLiteral("/test/tty0");
    const QString second = QStringLiteral("/test/tty1");
    const QString alias = QStringLiteral("usb:1546:01a9:R1");
    PositionReceiverSettings settings;
    settings.enabled()->setRawValue(true);
    settings.connectionType()->setRawValue(RTKSettings::Serial);
    settings.serialDevice()->setRawValue(alias);
    TestSerialPorts ports({usbPort(first, alias), serialPort(second)});
    ScriptedGPSReceiver harness(nullptr, {.positionOnly = true, .serialPorts = &ports.manager});
    GPSReceiver& receiver = harness.receiver;
    GPSSettingsBindings::bindPositionReceiver(&settings, &receiver);
    receiver.tick();
    QCOMPARE(receiver.activeEndpoint(), first);
    harness.workers.current()->ready();

    // An external settings edit selects the next connection without unplugging this one.
    settings.serialDevice()->setRawValue(second);
    ports.manager.rescan();
    receiver.tick();
    QCOMPARE(receiver.configuration().serialDevice, second);
    QCOMPARE(receiver.activeEndpoint(), first);
    QVERIFY(receiver.facts()->telemetryAvailable());
    QCOMPARE(harness.workers.count(), 1);

    // The original alias moving still ends the session, even with both tty names present.
    ports.plug({serialPort(first), usbPort(second, alias)});
    QVERIFY(!receiver.hasReceiver());
    harness.workers.finishRetired();
    QVERIFY(receiver.connectReceiver());
    QCOMPARE(receiver.activeEndpoint(), second);
}

void GPSSettingsBindingsTest::_fixedRatePassiveUsb_data()
{
    QTest::addColumn<bool>("correctionsOnly");
    QTest::newRow("nmea") << false;
    QTest::newRow("rtcm-without-forwarding") << true;
}

void GPSSettingsBindingsTest::_fixedRatePassiveUsb()
{
    QFETCH(bool, correctionsOnly);
    const auto device = QStringLiteral("/test/tty-passive");
    const auto alias = QStringLiteral("usb:1546:01a9:passive");
    PositionReceiverSettings settings;
    settings.enabled()->setRawValue(true);
    settings.connectionType()->setRawValue(RTKSettings::Serial);
    settings.serialDevice()->setRawValue(device);
    settings.serialBaudRate()->setRawValue(38400);
    TestSerialPorts ports({usbPort(device, alias)});
    ScriptedGPSReceiver harness(nullptr, {.positionOnly = true, .serialPorts = &ports.manager});
    GPSReceiver& receiver = harness.receiver;
    GPSSettingsBindings::bindPositionReceiver(&settings, &receiver);
    QSignalSpy renamed(&receiver, &GPSReceiver::serialDeviceRenamed);
    receiver.tick();
    auto* worker = harness.workers.current();
    QVERIFY(worker);
    worker->ready({}, 38400);
    worker->input(GPSInputProblem::NotGNSS);
    ports.manager.rescan();
    QCOMPARE(settings.serialDevice()->rawValue().toString(), device);
    QCOMPARE(renamed.count(), 0);

    if (correctionsOnly) {
        worker->rtcm(rtcmStation1005());
    } else {
        worker->detected(GPSType::passive);
    }
    QCOMPARE(settings.serialDevice()->rawValue().toString(), alias);
    worker->rtcm(rtcmStation1005());
    ports.manager.rescan();
    QCOMPARE(renamed.count(), 1);
    QCOMPARE(harness.workers.count(), 1);
}

#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
namespace {

enum class UsbLinkCase
{
    Unique,
    Socket,
    SharedOnMove,
    SharedBeforeMove,
    SharedDuringRetry,
};

}  // namespace

void GPSSettingsBindingsTest::_baseReceiverFollowsUsbLink_data()
{
    QTest::addColumn<UsbLinkCase>("scenario");
    QTest::newRow("serial-number") << UsbLinkCase::Unique;
    QTest::newRow("socket") << UsbLinkCase::Socket;
    QTest::newRow("shared-on-move") << UsbLinkCase::SharedOnMove;
    QTest::newRow("shared-before-move") << UsbLinkCase::SharedBeforeMove;
    QTest::newRow("shared-during-retry") << UsbLinkCase::SharedDuringRetry;
}

void GPSSettingsBindingsTest::_baseReceiverFollowsUsbLink()
{
    QFETCH(UsbLinkCase, scenario);
    const bool unique = scenario != UsbLinkCase::Socket;
    const auto first = tempFilePath(QStringLiteral("ttyACM0"));
    const auto second = tempFilePath(QStringLiteral("ttyACM1"));
    const auto byId = tempFilePath(QStringLiteral("by-id"));
    const auto byPath = tempFilePath(QStringLiteral("by-path"));
    const auto device = byId + QStringLiteral("/receiver");
    const auto socket = byPath + QStringLiteral("/socket");
    const auto cleanup = qScopeGuard([&device] { QSettings().remove(QStringLiteral("GPS/SharedUsb/") + QGCFileHelper::computeHash(device.toUtf8())); });
    QVERIFY(QDir().mkdir(byId));
    QVERIFY(QDir().mkdir(byPath));
    QVERIFY(QFile(first).open(QIODevice::WriteOnly));
    QVERIFY(QFile(second).open(QIODevice::WriteOnly));
    QVERIFY(QFile::link(first, device));
    QVERIFY(QFile::link(first, socket));

    RTKSettings settings;
    settings.receiverRole()->setRawValue(RTKSettings::ConfiguredBase);
    settings.baseReceiverManufacturers()->setRawValue(GPS_AUTOMATIC_MANUFACTURER);
    settings.connectionType()->setRawValue(RTKSettings::Serial);
    settings.serialDevice()->setRawValue(first);
    settings.autoConnect()->setRawValue(true);
    auto port = rtkPort(first);
    if (unique) {
        port.physicalDeviceId = QStringLiteral("1546:01a9:123");
    }
    TestSerialPorts ports({port, rtkPort(second)});
    ScriptedGPSReceiver harness(nullptr, {.serialPorts = &ports.manager});
    GPSReceiver& receiver = harness.receiver;
    receiver._serial->setUsbLinkDirectory(tempDirPath());
    GPSSettingsBindings::bindReceiver(&settings, &receiver);
    receiver.tick();
    QCOMPARE(receiver.activeEndpoint(), first);
    ports.manager.rescan();
    QCOMPARE(settings.serialDevice()->rawValue().toString(), first);
    harness.workers.current()->detected(GPSType::ublox);
    harness.workers.current()->ready();
    const auto link = unique ? device : socket;
    QCOMPARE(settings.serialDevice()->rawValue().toString(), link);

    auto moved = rtkPort(second);
    moved.physicalDeviceId = port.physicalDeviceId;
    if (scenario == UsbLinkCase::SharedDuringRetry) {
        expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("session ended")));
        harness.workers.current()->fail(GPSConnectionError::DeviceError);
        verifyExpectedLogMessage();
        harness.workers.finishRetired();
        QVERIFY(receiver.reconnecting());
    }
    if (scenario == UsbLinkCase::SharedBeforeMove || scenario == UsbLinkCase::SharedDuringRetry) {
        ports.plug({port, moved});
        QCOMPARE(receiver.hasReceiver(), scenario == UsbLinkCase::SharedBeforeMove);
        QVERIFY(!receiver.reconnecting());
        QVERIFY(receiver.errorMessage().contains(QStringLiteral("serial number is shared")));
    }
    // A different device has already taken the original tty when the next scan runs.
    QVERIFY(QFile::remove(link));
    QVERIFY(QFile::link(second, link));
    ports.plug({scenario == UsbLinkCase::SharedOnMove ? port : rtkPort(first), moved});
    QVERIFY(!receiver.hasReceiver());
    harness.workers.finishRetired();
    receiver.tick();
    if (scenario == UsbLinkCase::SharedOnMove) {
        QVERIFY(!receiver.hasReceiver());
        QVERIFY(!receiver.connectReceiver());
        QVERIFY(receiver.errorMessage().contains(QStringLiteral("serial number is shared")));
        QCOMPARE(receiver.serialPortEntries().at(1).value, second);
        ports.plug({moved});
        receiver.tick();
        QVERIFY(!receiver.hasReceiver());

        // A fresh receiver and port inventory only see the remaining twin.
        TestSerialPorts afterRestart({moved});
        ScriptedGPSReceiver restarted(nullptr, {.serialPorts = &afterRestart.manager});
        restarted.receiver._serial->setUsbLinkDirectory(tempDirPath());
        restarted.receiver.setConfiguration(receiver.configuration());
        restarted.receiver.tick();
        QCOMPARE(restarted.workers.count(), 0);
        QVERIFY(restarted.receiver.errorMessage().contains(QStringLiteral("serial number is shared")));
        QVERIFY(!restarted.receiver.connectReceiver());
        QCOMPARE(restarted.receiver.serialPortEntries().at(0).value, second);
    }
    if (scenario != UsbLinkCase::Unique && scenario != UsbLinkCase::Socket) {
        QVERIFY(!receiver.hasReceiver());
        QVERIFY(QFile::remove(socket));
        QVERIFY(QFile::link(second, socket));
        settings.serialDevice()->setRawValue(second);
        QVERIFY(receiver.connectReceiver());
        harness.workers.current()->detected(GPSType::ublox);
        harness.workers.current()->ready();
        QCOMPARE(settings.serialDevice()->rawValue().toString(), socket);
    }
    QCOMPARE(receiver.activeEndpoint(), second);
}

void GPSSettingsBindingsTest::_sharedSerialHistoryFollowsSocket()
{
    QVERIFY(QDir(tempDirPath()).mkdir(QStringLiteral("by-path")));
    const auto first = tempFilePath(QStringLiteral("ttyACM0"));
    const auto second = tempFilePath(QStringLiteral("ttyACM1"));
    const auto left = tempFilePath(QStringLiteral("by-path/left"));
    const auto right = tempFilePath(QStringLiteral("by-path/right"));
    QVERIFY(QFile(first).open(QIODevice::WriteOnly));
    QVERIFY(QFile(second).open(QIODevice::WriteOnly));
    QVERIFY(QFile::link(first, left));
    QVERIFY(QFile::link(second, right));
    auto a = rtkPort(first);
    auto b = rtkPort(second);
    a.physicalDeviceId = b.physicalDeviceId = QStringLiteral("1:2:shared");
    TestSerialPorts ports({a, b});
    ports.manager.rescan();
    ScriptedGPSReceiver harness(nullptr, {.serialPorts = &ports.manager});
    GPSReceiver& receiver = harness.receiver;
    receiver._serial->setUsbLinkDirectory(tempDirPath());
    const auto leftKey = receiver._memory(true, {}, first).detectionKey();
    const auto rightKey = receiver._memory(true, {}, second).detectionKey();
    const auto cleanup = qScopeGuard([&] {
        QSettings().remove(leftKey);
        QSettings().remove(rightKey);
    });
    QVERIFY(leftKey != rightKey);
    const auto connectAt = [&](const QString& device, unsigned baud) {
        receiver.setConfiguration(serialConfiguration(kPassiveManufacturer, device, 0));
        QVERIFY(receiver.connectReceiver());
        harness.workers.current()->ready({}, baud);
        receiver.disconnectReceiver();
        harness.workers.finishRetired();
    };
    connectAt(first, 38400);
    connectAt(second, 9600);
    QVERIFY(QFile::remove(left));
    QVERIFY(QFile::remove(right));
    QVERIFY(QFile::link(second, left));
    QVERIFY(QFile::link(first, right));
    ports.manager.rescan();
    receiver.setConfiguration(serialConfiguration(kPassiveManufacturer, left, 0));
    QVERIFY(receiver.connectReceiver());
    QCOMPARE(receiver.activeEndpoint(), second);
    QCOMPARE(harness.workers.current()->capturedConfig().preferred.baud, 38400U);
    receiver.disconnectReceiver();
    harness.workers.finishRetired();
    receiver.setConfiguration(serialConfiguration(kPassiveManufacturer, first, 0));
    QVERIFY(receiver.connectReceiver());
    QCOMPARE(harness.workers.current()->capturedConfig().preferred.baud, 9600U);
}

void GPSSettingsBindingsTest::_positionReceiverFollowsUsbSocket()
{
    const auto first = tempFilePath(QStringLiteral("ttyACM0"));
    const auto second = tempFilePath(QStringLiteral("ttyACM1"));
    QVERIFY(QDir(tempDirPath()).mkdir(QStringLiteral("by-path")));
    const auto socket = tempFilePath(QStringLiteral("by-path/usb-position"));
    QVERIFY(QFile(first).open(QIODevice::WriteOnly));
    QVERIFY(QFile(second).open(QIODevice::WriteOnly));
    QVERIFY(QFile::link(first, socket));

    PositionReceiverSettings settings;
    settings.enabled()->setRawValue(true);
    settings.connectionType()->setRawValue(RTKSettings::Serial);
    settings.serialDevice()->setRawValue(first);
    TestSerialPorts ports({rtkPort(first), rtkPort(second)});
    ScriptedGPSReceiver harness(nullptr, {.positionOnly = true, .serialPorts = &ports.manager});
    GPSReceiver& receiver = harness.receiver;
    receiver._serial->setUsbLinkDirectory(tempDirPath());
    GPSSettingsBindings::bindPositionReceiver(&settings, &receiver);
    receiver.tick();
    QCOMPARE(receiver.activeEndpoint(), first);
    harness.workers.current()->ready();
    QCOMPARE(settings.serialDevice()->rawValue().toString(), socket);

    // Both tty names are still listed when the next scan runs, but they now belong to opposite receivers.
    QVERIFY(QFile::remove(socket));
    QVERIFY(QFile::link(second, socket));
    ports.manager.rescan();
    QVERIFY(!receiver.hasReceiver());
    harness.workers.finishRetired();
    receiver.tick();
    QCOMPARE(receiver.activeEndpoint(), second);
    harness.workers.current()->ready();
    QCOMPARE(settings.serialDevice()->rawValue().toString(), socket);

    // Even disabled, the saved socket protects every interface of its current device from base discovery.
    settings.enabled()->setRawValue(false);
    harness.workers.finishRetired();
    auto sibling = rtkPort(tempFilePath(QStringLiteral("ttyACM2")));
    auto position = rtkPort(second);
    auto other = rtkPort(first);
    sibling.physicalDeviceId = position.physicalDeviceId = QStringLiteral("/sys/devices/usb3/3-1");
    other.physicalDeviceId = QStringLiteral("/sys/devices/usb3/3-2");
    ports.plug({sibling, position, other});
    ScriptedGPSReceiver base(nullptr, {.serialPorts = &ports.manager});
    base.receiver.setOtherReceiver(&receiver);
    QCOMPARE(base.receiver.rtkReceiverPorts(), QStringList{first});
    settings.serialDevice()->setRawValue(QString());
    QCOMPARE(base.receiver.rtkReceiverPorts(), QStringList({sibling.systemLocation, first}));
}
#endif
#endif

void GPSSettingsBindingsTest::_persistentConsentScope_data()
{
    QTest::addColumn<QString>("setting");
    QTest::addColumn<bool>("keepsConsent");
    // The permission covers one receiver, connection and base selection.
    for (const auto* setting : {"serial-device", "baud-rate", "base-mode", "manufacturer", "role", "connection-type", "tcp-host", "tcp-port", "udp-port", "bluetooth-address"}) {
        QTest::newRow(setting) << QString::fromLatin1(setting) << false;
    }
    QTest::newRow("bluetooth-name") << QStringLiteral("bluetooth-name") << true;
    QTest::newRow("survey-accuracy") << QStringLiteral("survey-accuracy") << true;
    QTest::newRow("auto-connect") << QStringLiteral("auto-connect") << true;
}

void GPSSettingsBindingsTest::_persistentConsentScope()
{
    QFETCH(QString, setting);
    QFETCH(bool, keepsConsent);
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    auto configuration = receiverConfiguration(gpsReceiverManufacturerForType(GPSType::quectel));
    receiver.setConfiguration(configuration);
    QSignalSpy changed(&receiver, &GPSReceiver::persistentChangesAllowedChanged);
    receiver.setPersistentChangesAllowed(true);
    QVERIFY(receiver.persistentChangesAllowed());
    QCOMPARE(changed.size(), 1);

    if (setting == QStringLiteral("serial-device")) {
        configuration.serialDevice = QStringLiteral("/test/other");
    } else if (setting == QStringLiteral("baud-rate")) {
        configuration.serialBaudRate = 230400;
    } else if (setting == QStringLiteral("base-mode")) {
        configuration.base.mode = GPSBaseStationConfig::Fixed{};
    } else if (setting == QStringLiteral("manufacturer")) {
        configuration.baseReceiverManufacturer = gpsReceiverManufacturerForType(GPSType::ublox);
    } else if (setting == QStringLiteral("role")) {
        configuration.receiverRole = RTKSettings::Passive;
    } else if (setting == QStringLiteral("connection-type")) {
        configuration.connectionType = RTKSettings::Tcp;
    } else if (setting == QStringLiteral("tcp-host")) {
        configuration.tcpHost = QStringLiteral("other.example");
    } else if (setting == QStringLiteral("tcp-port")) {
        configuration.tcpPort = 2102;
    } else if (setting == QStringLiteral("udp-port")) {
        configuration.udpPort = 14402;
    } else if (setting == QStringLiteral("bluetooth-address")) {
        configuration.bluetoothAddress = QStringLiteral("00:11:22:AA:BB:CC");
    } else if (setting == QStringLiteral("bluetooth-name")) {
        configuration.bluetoothName = QStringLiteral("Renamed receiver");
    } else if (setting == QStringLiteral("survey-accuracy")) {
        std::get<GPSBaseStationConfig::SurveyIn>(configuration.base.mode).accuracyMeters = 5.;
    } else {
        configuration.autoConnect = !configuration.autoConnect;
    }
    receiver.setConfiguration(configuration);
    QCOMPARE(receiver.persistentChangesAllowed(), keepsConsent);
    QCOMPARE(changed.size(), keepsConsent ? 1 : 2);
}

void GPSSettingsBindingsTest::_persistentConsentIsSpentOnConnect_data()
{
    QTest::addColumn<int>("manufacturer");
    QTest::addColumn<bool>("granted");
    QTest::addColumn<bool>("expected");
    const int quectel = gpsReceiverManufacturerForType(GPSType::quectel);
    const int ublox = gpsReceiverManufacturerForType(GPSType::ublox);
    QTest::newRow("quectel-granted") << quectel << true << true;
    QTest::newRow("quectel-withheld") << quectel << false << false;
    // Families that cannot save settings never receive the permission.
    QTest::newRow("ublox-granted") << ublox << true << false;
}

void GPSSettingsBindingsTest::_persistentConsentIsSpentOnConnect()
{
    QFETCH(int, manufacturer);
    QFETCH(bool, granted);
    QFETCH(bool, expected);
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    auto configuration = receiverConfiguration(manufacturer);
    useTcp(configuration);
    receiver.setConfiguration(configuration);
    receiver.setPersistentChangesAllowed(granted);

    QVERIFY(receiver.connectReceiver());
    QVERIFY(harness.workers.current());
    QCOMPARE(harness.workers.current()->capturedConfig().allowPersistentChanges, expected);
    QVERIFY(!receiver.persistentChangesAllowed());

    // A session change or disconnect withdraws a permission granted while connected.
    receiver.setPersistentChangesAllowed(true);
    receiver.disconnectReceiver();
    QVERIFY(!receiver.persistentChangesAllowed());
}

void GPSSettingsBindingsTest::_effectiveConnection_data()
{
    QTest::addColumn<int>("role");
    QTest::addColumn<int>("saved");
    QTest::addColumn<int>("effective");
    QTest::addColumn<bool>("supported");
#ifdef QGC_NO_SERIAL_LINK
    const int serial = RTKSettings::Tcp;
#else
    const int serial = RTKSettings::Serial;
#endif
    QTest::newRow("base-serial") << int(RTKSettings::ConfiguredBase) << int(RTKSettings::Serial) << serial << true;
    QTest::newRow("base-tcp") << int(RTKSettings::ConfiguredBase) << int(RTKSettings::Tcp) << int(RTKSettings::Tcp) << true;
    QTest::newRow("base-udp") << int(RTKSettings::ConfiguredBase) << int(RTKSettings::Udp) << int(RTKSettings::Udp) << false;
    QTest::newRow("passive-udp") << int(RTKSettings::Passive) << int(RTKSettings::Udp) << int(RTKSettings::Udp) << true;
    QTest::newRow("unknown-type") << int(RTKSettings::ConfiguredBase) << 7 << serial << true;
}

void GPSSettingsBindingsTest::_effectiveConnection()
{
    QFETCH(int, role);
    QFETCH(int, saved);
    QFETCH(int, effective);
    QFETCH(bool, supported);
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    QSignalSpy changed(&receiver, &GPSReceiver::configurationChanged);
    auto configuration = receiverConfiguration();
    configuration.receiverRole = static_cast<RTKSettings::ReceiverRole>(role);
    configuration.connectionType = static_cast<RTKSettings::ConnectionType>(saved);
    receiver.setConfiguration(configuration);
    QCOMPARE(int(receiver.effectiveConnectionType()), effective);
    QCOMPARE(receiver.connectionSupported(), supported);
    QCOMPARE(receiver.property("effectiveConnectionType").toInt(), effective);
    QVERIFY(changed.size() <= 1);
}

void GPSSettingsBindingsTest::_runtimeSettingsDoNotRequireAppRestart()
{
    RTKSettings settings;
    // The bindings apply every receiver setting to the running receiver.
    for (const Fact* fact : GPSSettingsBindings::_boundFacts(&settings)) {
        QVERIFY2(!fact->qgcRebootRequired(), qPrintable(fact->name()));
        QVERIFY2(!fact->vehicleRebootRequired(), qPrintable(fact->name()));
    }
}

void GPSSettingsBindingsTest::_ntripSettingsBinding()
{
    auto* settings = SettingsManager::instance()->ntripSettings();
    settings->ntripServerConnectEnabled()->setRawValue(false);

    const NTRIPManager::Configuration expected{
        .connection = {.host = QStringLiteral("caster.example.com"),
                       .port = 443,
                       .username = QStringLiteral("user"),
                       .password = QStringLiteral("private-password"),
                       .mountpoint = QStringLiteral("MOUNT"),
                       .useTls = true,
                       .allowSelfSignedCerts = true,
                       .pinnedCertificate = QStringLiteral("caster.example.com:443|") + QString(64, u'a')},
        .filter = {.whitelist = QStringLiteral("1005,1077")},
        .gga = {.source = NTRIPGgaReporter::PositionSource::GCSPosition, .interval = std::chrono::seconds(7)},
        .requireVehicle = true};
    settings->ntripServerHostAddress()->setRawValue(expected.connection.host);
    settings->ntripServerPort()->setRawValue(expected.connection.port);
    settings->ntripUsername()->setRawValue(expected.connection.username);
    settings->ntripPassword()->setRawValue(expected.connection.password);
    settings->ntripMountpoint()->setRawValue(expected.connection.mountpoint);
    settings->ntripUseTls()->setRawValue(expected.connection.useTls);
    settings->ntripAllowSelfSignedCerts()->setRawValue(expected.connection.allowSelfSignedCerts);
    settings->ntripPinnedCertificate()->setRawValue(expected.connection.pinnedCertificate);
    settings->ntripWhitelist()->setRawValue(expected.filter.whitelist);
    settings->ntripGgaPositionSource()->setRawValue(static_cast<int>(expected.gga.source));
    settings->ntripRequireVehicle()->setRawValue(expected.requireVehicle);
    settings->ntripFailoverEnabled()->setRawValue(false);
    settings->ntripSavedCasters()->setRawValue(QString());
    settings->ntripGgaIntervalSec()->setRawValue(7);

    NTRIPManager manager;
    GPSSettingsBindings::bindNtrip(settings, &manager);
    const NTRIPManager::Configuration configuration = manager.configuration();
    QVERIFY(!configuration.enabled);
    QCOMPARE(configuration, expected);
    // The manager is given the saved casters to go on to, as they are when the list changes, and whether it may.
    settings->ntripServerConnectEnabled()->setRawValue(false);
    QVERIFY(settings->saveConnectionAsCaster(QStringLiteral("Backup")));
    settings->ntripFailoverEnabled()->setRawValue(true);
    QVERIFY(manager.configuration().failover);
    QCOMPARE(manager.configuration().savedCasters.size(), 1);
    const NTRIPManager::SavedCaster backup = manager.configuration().savedCasters.constFirst();
    QCOMPARE(backup.name, QStringLiteral("Backup"));
    QCOMPARE(backup.connection, expected.connection);
    QVERIFY(settings->removeSavedCaster(backup.name));
    QVERIFY(manager.configuration().savedCasters.isEmpty());

    settings->ntripServerConnectEnabled()->setRawValue(true);
    QVERIFY(manager.configuration().enabled);
}

void GPSSettingsBindingsTest::_certificatePinWriteBackKeepsConnection()
{
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    NTRIPSettings settings;
    settings.ntripServerHostAddress()->setRawValue(QStringLiteral("caster.example.com"));
    settings.ntripServerPort()->setRawValue(2101);
    settings.ntripMountpoint()->setRawValue(QStringLiteral("TEST"));
    settings.ntripUseTls()->setRawValue(true);
    settings.ntripAllowSelfSignedCerts()->setRawValue(true);
    settings.ntripServerConnectEnabled()->setRawValue(true);
    GPSSettingsBindings::bindNtrip(&settings, &manager);
    auto* transport = injectMockTransport(manager, true);
    manager.init();
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connected);
    auto* replacement = injectMockTransport(manager, true);
    QSignalSpy pins(&manager, &NTRIPManager::certificatePinChanged);

    const QString pin = QStringLiteral("caster.example.com:2101|") + QString(64, QLatin1Char('a'));
    emit transport->certificatePinned(pin);
    QCOMPARE(pins.size(), 1);
    QCOMPARE(pins.first().first().toString(), pin);

    // An unrelated Fact rebuilds the configuration before any queued write-back could run.
    settings.ntripGgaIntervalSec()->setRawValue(9);
    deliverQueuedCalls();
    QCOMPARE(settings.ntripPinnedCertificate()->rawValue().toString(), pin);
    QCOMPARE(manager.configuration().connection.pinnedCertificate, pin);
    QVERIFY(scheduler.advanceBy(SETTINGS_DEBOUNCE));
    QCOMPARE(pins.size(), 1);
    QCOMPARE(transport->stopCount, 0);
    QCOMPARE(replacement->startCount, 0);
    QCOMPARE(manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connected);
    settings.ntripServerHostAddress()->setRawValue(QStringLiteral("other.example.com"));
    QVERIFY(!manager.configuration().connection.validCertificatePin(pin));
    settings.ntripAllowSelfSignedCerts()->setRawValue(false);
    settings.ntripAllowSelfSignedCerts()->setRawValue(true);
    deliverQueuedCalls();
    QVERIFY(settings.ntripPinnedCertificate()->rawValue().toString().isEmpty());
    QVERIFY(manager.configuration().connection.pinnedCertificate.isEmpty());
    manager.shutdown();
}

void GPSSettingsBindingsTest::_settingsLogRedactsSecrets_data()
{
    QTest::addColumn<Fact*>("fact");
    QTest::addColumn<QVariant>("value");
    QTest::addColumn<QVariant>("changed");
    QTest::addColumn<bool>("redacted");
    NTRIPSettings* const ntrip = SettingsManager::instance()->ntripSettings();
    RTKSettings* const rtk = SettingsManager::instance()->rtkSettings();
    QTest::newRow("ntrip-password") << ntrip->ntripPassword() << QVariant(QStringLiteral("private-password")) << QVariant(QStringLiteral("changed-password")) << true;
    // The saved casters are stored with their passwords.
    const auto casters = [](const char* password) {
        return QVariant(QStringLiteral(R"([{"name":"Backup","host":"backup.example.com","port":2101,"password":"%1"}])").arg(QLatin1String(password)));
    };
    QTest::newRow("ntrip-saved-casters") << ntrip->ntripSavedCasters() << casters("private-password") << casters("changed-password") << true;
    QTest::newRow("caster-password") << SettingsManager::instance()->gpsCorrectionSettings()->rtcmCasterPassword() << QVariant(QStringLiteral("private-password"))
                                     << QVariant(QStringLiteral("changed-password")) << true;
    QTest::newRow("ntrip-mountpoint") << ntrip->ntripMountpoint() << QVariant(QStringLiteral("MOUNT")) << QVariant(QStringLiteral("OTHER")) << false;
    QTest::newRow("base-latitude") << rtk->fixedBasePositionLatitude() << QVariant(12.3456789) << QVariant(12.5678) << true;
    QTest::newRow("base-longitude") << rtk->fixedBasePositionLongitude() << QVariant(98.7654321) << QVariant(98.1234) << true;
    QTest::newRow("base-altitude") << rtk->fixedBasePositionAltitude() << QVariant(543.21) << QVariant(432.1) << true;
    QTest::newRow("antenna-height") << rtk->fixedBaseAntennaHeight() << QVariant(1.234) << QVariant(2.345) << true;
    QTest::newRow("base-mode") << rtk->useFixedBasePosition() << QVariant(static_cast<int>(BaseModeDefinition::Mode::BaseFixed))
                               << QVariant(static_cast<int>(BaseModeDefinition::Mode::BaseSurveyIn)) << false;
}

void GPSSettingsBindingsTest::_settingsLogRedactsSecrets()
{
    QFETCH(Fact*, fact);
    QFETCH(QVariant, value);
    QFETCH(QVariant, changed);
    QFETCH(bool, redacted);
    SettingsManager::instance()->ntripSettings()->ntripServerConnectEnabled()->setRawValue(false);
    fact->setRawValue(value);
    const QString boundValue = fact->rawValue().toString();
    const QString category = QStringLiteral("GPS.GPSSettingsBindings");
    const TestFixtures::LoggingCategoryFixture logging(category);
    ignoreLogMessage("GPS.GPSSettingsBindings", QtDebugMsg, QRegularExpression(QStringLiteral(".*")));
    NTRIPManager ntrip;
    GPSSettingsBindings::bindNtrip(SettingsManager::instance()->ntripSettings(), &ntrip);
    GPSReceiver receiver;
    GPSSettingsBindings::bindReceiver(SettingsManager::instance()->rtkSettings(), &receiver);
    GPSCorrectionManager corrections;
    GPSSettingsBindings::bindCorrections(SettingsManager::instance()->gpsCorrectionSettings(), &corrections);
    fact->setRawValue(changed);
    const QString changedValue = fact->rawValue().toString();

    // The bindings log each setting when bound and when it changes, a redacted one only as set or empty.
    const QStringList logged = GPSTest::debugMessages(category);
    const auto line = [&fact](const QString& shown) { return QStringLiteral("%1 = %2").arg(fact->name(), shown); };
    if (redacted) {
        QCOMPARE(logged.count(line(QStringLiteral("<set>"))), 2);
        const QString all = logged.join(QLatin1Char('\n'));
        QVERIFY2(!all.contains(boundValue) && !all.contains(changedValue), qPrintable(all));
    } else {
        QCOMPARE(logged.count(line(boundValue)), 1);
        QCOMPARE(logged.count(line(changedValue)), 1);
    }
}

void GPSSettingsBindingsTest::_settingsBindingsCoverEveryFact_data()
{
    QTest::addColumn<SettingsGroup*>("group");
    QTest::addColumn<QList<Fact*>>("bound");

    // Only the active settings are sent to the receiver.
    SettingsManager* const settings = SettingsManager::instance();
    QTest::newRow("PositionReceiver") << static_cast<SettingsGroup*>(settings->positionReceiverSettings())
                                      << GPSSettingsBindings::_boundFacts(settings->positionReceiverSettings());
    QTest::newRow("RTK") << static_cast<SettingsGroup*>(settings->rtkSettings()) << GPSSettingsBindings::_boundFacts(settings->rtkSettings());
    QTest::newRow("NTRIP") << static_cast<SettingsGroup*>(settings->ntripSettings()) << GPSSettingsBindings::_boundFacts(settings->ntripSettings());
    QTest::newRow("GPSCorrection") << static_cast<SettingsGroup*>(settings->gpsCorrectionSettings()) << GPSSettingsBindings::_boundFacts(settings->gpsCorrectionSettings());
}

void GPSSettingsBindingsTest::_settingsBindingsCoverEveryFact()
{
    QFETCH(SettingsGroup*, group);
    QFETCH(QList<Fact*>, bound);

    const QMetaObject* const metaObject = group->metaObject();
    for (int i = SettingsGroup::staticMetaObject.propertyCount(); i < metaObject->propertyCount(); ++i) {
        const QMetaProperty property = metaObject->property(i);
        if (property.metaType() != QMetaType::fromType<Fact*>()) {
            continue;
        }
        Fact* const fact = property.read(group).value<Fact*>();
        const auto rtk = SettingsManager::instance()->rtkSettings();
        if (fact == rtk->savedBaseSites() || fact == rtk->fixedBasePositionFormat()) {
            QVERIFY(!bound.contains(fact));
        } else {
            QVERIFY2(bound.count(fact) == 1, qPrintable(QStringLiteral("%1 must be bound once").arg(QString::fromLatin1(property.name()))));
        }
    }
}

UT_REGISTER_TEST(GPSSettingsBindingsTest)
