#include "GPSManagerTest.h"

#include <chrono>
#include <memory>

#include <QtCore/QDateTime>
#include <QtCore/QMetaEnum>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtPositioning/QGeoCoordinate>
#include <QtPositioning/QGeoPositionInfo>
#include <QtTest/QSignalSpy>

#include "Fact.h"
#include "FactGroup.h"
#include "GPSCorrectionManager.h"
#include "GPSCorrectionSettings.h"
#include "GPSManager.h"
#include "GPSReceiver.h"
#include "GPSReceiverFactGroup.h"
#include "GPSSourceHealth.h"
#include "GeoidHeight.h"
#include "LinkManager.h"
#include "ManualScheduler.h"
#include "NMEASentence.h"
#include "NTRIP/Support/MockNTRIPTransport.h"
#include "NTRIP/Support/NTRIPTestBase.h"
#include "NTRIPManager.h"
#include "NTRIPSettings.h"
#include "NTRIPVehicleGgaSource.h"
#include "PositionManager.h"
#include "PositionReceiverSettings.h"
#include "Protocols/Support/ProtocolTestPackets.h"
#include "RTKSettings.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"
#include "Receiver/Support/ScriptedReceiverWorker.h"
#include "SettingsManager.h"
#include "Support/GPSQmlTestHelpers.h"
#include "Support/GPSTestHelpers.h"
#include "Vehicle.h"
#include "VehicleGPSFactGroup.h"

void GPSManagerTest::_correctionState()
{
    using State = GPSCorrectionManager::State;
    ManualScheduler scheduler;
    GPSManager manager(nullptr, &scheduler);
    const auto advanceTick = [&scheduler] { return scheduler.advanceBy(std::chrono::seconds(1)); };
    GPSCorrectionManager* const corrections = manager.corrections();
    QSignalSpy changes(corrections, &GPSCorrectionManager::stateChanged);
    QCOMPARE(corrections->state(), State::Inactive);

    // An enabled source that has delivered nothing is waiting.
    corrections->setConfiguration({.udpInput = {.enabled = true, .port = 0}, .udpOutput = {}});
    QCOMPARE(corrections->state(), State::Waiting);
    corrections->setConfiguration({});
    QCOMPARE(corrections->state(), State::Inactive);

    // So is an open source until its first frame.
    auto ntrip = corrections->openSource(GPSCorrectionSettings::Ntrip, QStringLiteral("caster"));
    QVERIFY(advanceTick());
    QCOMPARE(corrections->state(), State::Waiting);
    ntrip->submit(GPSTest::rtcmMessage(1005, 20), scheduler.nowMs());
    QVERIFY(advanceTick());
    QCOMPARE(corrections->state(), State::Fresh);
    ntrip.reset();
    QVERIFY(advanceTick());
    QCOMPARE(corrections->state(), State::Inactive);
    QCOMPARE(changes.count(), 5);
}

void GPSManagerTest::_positionManagerLifecycle()
{
    using Mode = PositionManager::SourceMode;
    using Status = PositionManager::SourceStatus;
    SettingsManager::instance()->ntripSettings()->ntripServerConnectEnabled()->setRawValue(false);
    Fact* const sourceSetting = SettingsManager::instance()->rtkSettings()->gcsPositionSource();
    sourceSetting->setRawValue(static_cast<int>(Mode::InternalOnly));
    // Receiver connection polling runs on this clock, which the test never advances.
    ManualScheduler scheduler;
    GPSManager manager(nullptr, &scheduler);
    PositionManager* const positions = manager.positionManager();
    // Unit tests never create Qt's platform source.
    positions->setPlatformSourceFactory([](QObject* parent) {
        auto* const source = new GPSTest::PositionSource;
        source->setParent(parent);
        return source;
    });
    QCOMPARE(positions->configuration().sourceMode, Mode::Automatic);
    QCOMPARE(positions->sourceStatus(), Status::NoSource);

    manager.init();
    QCOMPARE(positions->configuration().sourceMode, Mode::InternalOnly);
    // init() has either requested location permission or bound the platform source.
    QVERIFY(positions->sourceStatus() != Status::NoSource);
    sourceSetting->setRawValue(static_cast<int>(Mode::ReceiverOnly));
    QCOMPARE(positions->configuration().sourceMode, Mode::ReceiverOnly);
    SettingsManager::instance()->rtkSettings()->gcsHeadingOffset()->setRawValue(90);
    QCOMPARE(positions->configuration().headingOffsetDegrees, 90);

    manager.shutdown();
    sourceSetting->setRawValue(static_cast<int>(Mode::Automatic));
    QCOMPARE(positions->configuration().sourceMode, Mode::ReceiverOnly);
}

void GPSManagerTest::_sourceModeMatchesSetting()
{
    const Fact* const setting = SettingsManager::instance()->rtkSettings()->gcsPositionSource();
    const QMetaEnum modes = QMetaEnum::fromType<PositionManager::SourceMode>();
    QCOMPARE(setting->enumValues().size(), modes.keyCount());
    for (int i = 0; i < modes.keyCount(); ++i) {
        QCOMPARE(setting->enumValues().at(i).toInt(), modes.value(i));
    }
}

namespace {

using namespace std::chrono_literals;
using Mode = PositionManager::SourceMode;

constexpr double kBase = 47.0;
constexpr double kDevice = 48.0;
constexpr double kPosition = 49.0;

/// A surveyed base, the platform location and a separate passive position receiver, with distinct latitudes.
struct DualReceivers
{
    explicit DualReceivers(Mode mode = Mode::Automatic)
    {
        auto* const settings = SettingsManager::instance();
        auto* const rtk = settings->rtkSettings();
        settings->ntripSettings()->ntripServerConnectEnabled()->setRawValue(false);
        rtk->receiverRole()->setRawValue(RTKSettings::ConfiguredBase);
        rtk->baseReceiverManufacturers()->setRawValue(gpsReceiverManufacturerForType(GPSType::ublox));
        rtk->useFixedBasePosition()->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseSurveyIn));
        rtk->connectionType()->setRawValue(RTKSettings::Tcp);
        rtk->tcpHost()->setRawValue(QStringLiteral("base.test"));
        rtk->tcpPort()->setRawValue(2101);
        rtk->autoConnect()->setRawValue(true);
        rtk->gcsPositionSource()->setRawValue(static_cast<int>(mode));
        position->enabled()->setRawValue(position->enabled()->rawDefaultValue());
        position->connectionType()->setRawValue(RTKSettings::Tcp);
        position->tcpHost()->setRawValue(QStringLiteral("position.test"));
        position->tcpPort()->setRawValue(2102);
        position->sendCorrections()->setRawValue(true);

        positions->setPlatformSourceFactory([this](QObject*) { return &device; });
        manager.receiver()->setWorkerFactory(baseWorkers.workerFactory());
        manager.positionReceiver()->setWorkerFactory(positionWorkers.workerFactory());
        manager.init();
        positions->setInternalPositionSource(&device, PositionManager::SourceStatus::WaitingForFix);
        QObject::connect(positions, &PositionManager::gcsPositionChanged, &manager, [this](const QGeoCoordinate& coordinate) {
            if (coordinate.isValid()) {
                published.append(coordinate.latitude());
            }
        });
    }

    bool startBase()
    {
        if (!scheduler.advanceBy(GPSReceiver::POLL_INTERVAL) || !baseWorkers.current() || positionWorkers.count()) {
            return false;
        }
        baseWorkers.current()->ready();
        baseWorkers.current()->survey({.position = {.latitudeDegrees = kBase, .longitudeDegrees = 8, .altitudeMeters = 510}, .meanAccuracyMeters = 1.0, .valid = true});
        return runFor(PositionManager::RECOVERY_DELAY);
    }

    bool enablePosition()
    {
        published.clear();
        position->enabled()->setRawValue(true);
        report();
        if (latitude() == kBase || !scheduler.advanceBy(GPSReceiver::POLL_INTERVAL) || !positionWorkers.current()) {
            return false;
        }
        positionWorkers.current()->ready();
        report();
        return true;
    }

    // The surveyed base and device keep reporting even when the position receiver falls silent.
    void report()
    {
        baseWorkers.current()->position(GPSTest::fixReport(GPSFixQuality::NoFix));
        if (device.active) {
            QGeoPositionInfo fix(QGeoCoordinate(kDevice, 8), QDateTime::currentDateTimeUtc());
            fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
            device.publish(fix);
        }
        if (reporting) {
            GPSPositionReport fix = GPSTest::fixReport(GPSFixQuality::Fix3D);
            fix.navigation.latitudeDegrees = kPosition;
            fix.navigation.longitudeDegrees = 8;
            fix.navigation.horizontalAccuracyMeters = 1.0f;
            positionWorkers.current()->position(fix);
        }
    }

    bool runFor(std::chrono::milliseconds duration)
    {
        report();
        for (auto elapsed = 0ms; elapsed < duration; elapsed += 1s) {
            if (!scheduler.advanceBy(1s)) {
                return false;
            }
            report();
        }
        return true;
    }

    double latitude() const { return positions->acceptedObservation() ? positions->gcsPosition().latitude() : qQNaN(); }

    PositionReceiverSettings* const position = SettingsManager::instance()->positionReceiverSettings();
    GPSTest::PositionSource device;
    GPSTest::ScriptedReceiverWorkerFactory baseWorkers;
    GPSTest::ScriptedReceiverWorkerFactory positionWorkers;
    QList<double> published;
    bool reporting = false;
    ManualScheduler scheduler;
    GPSManager manager{nullptr, &scheduler};
    PositionManager* const positions = manager.positionManager();
};

void positionModes()
{
    QTest::addColumn<Mode>("mode");
    QTest::addColumn<double>("silent");
    QTest::newRow("best-available") << Mode::Automatic << kDevice;
    QTest::newRow("receiver-only") << Mode::ReceiverOnly << qQNaN();
}

}  // namespace

void GPSManagerTest::_connectionPolling()
{
    DualReceivers pair;
    pair.position->enabled()->setRawValue(true);
    LinkManager* const links = LinkManager::instance();
    const auto allowConnections = qScopeGuard([links] { links->setConnectionsAllowed(); });
    links->setConnectionsSuspended(QStringLiteral("GPSManagerTest"));
    QVERIFY(pair.scheduler.advanceBy(GPSReceiver::POLL_INTERVAL));
    QCOMPARE(pair.baseWorkers.count(), 0);
    QCOMPARE(pair.positionWorkers.count(), 0);
    links->setConnectionsAllowed();
    QVERIFY(pair.scheduler.advanceBy(GPSReceiver::POLL_INTERVAL - 1ms));
    QCOMPARE(pair.baseWorkers.count(), 0);
    QCOMPARE(pair.positionWorkers.count(), 0);
    QVERIFY(pair.scheduler.advanceBy(1ms));
    QCOMPARE(pair.baseWorkers.count(), 1);
    QCOMPARE(pair.positionWorkers.count(), 1);
    QVERIFY(pair.manager.receiver()->hasReceiver());
    QVERIFY(pair.manager.positionReceiver()->hasReceiver());

    pair.manager.shutdown();
    QVERIFY(!pair.manager.receiver()->hasReceiver());
    QVERIFY(!pair.manager.positionReceiver()->hasReceiver());
    QVERIFY(pair.scheduler.advanceBy(2 * GPSReceiver::POLL_INTERVAL));
    QCOMPARE(pair.baseWorkers.count(), 1);
    QCOMPARE(pair.positionWorkers.count(), 1);
}

void GPSManagerTest::_positionReceiverGivesGcsPosition_data()
{
    positionModes();
}

void GPSManagerTest::_positionReceiverGivesGcsPosition()
{
    QFETCH(Mode, mode);
    QFETCH(double, silent);
    DualReceivers pair(mode);
    QVERIFY(pair.startBase());
    QCOMPARE(pair.latitude(), kBase);
    QCOMPARE(pair.positions->selectedSourceName(), PositionManager::tr("GNSS receiver"));

    QVERIFY(pair.enablePosition());
    QCOMPARE(pair.positionWorkers.current()->type(), GPSType::passive);
    QCOMPARE(pair.latitude(), silent);
    pair.reporting = true;
    QVERIFY(pair.runFor(PositionManager::RECOVERY_DELAY));
    QCOMPARE(pair.latitude(), kPosition);
    QCOMPARE(pair.positions->selectedSourceName(), PositionManager::tr("Position receiver"));

    pair.reporting = false;
    QVERIFY(pair.runFor(GPSSourceHealth::FRESHNESS_TIMEOUT));
    QCOMPARE(pair.latitude(), silent);
    pair.reporting = true;
    QVERIFY(pair.runFor(PositionManager::RECOVERY_DELAY));
    QCOMPARE(pair.latitude(), kPosition);
    QVERIFY(!pair.published.contains(kBase));

    pair.reporting = false;
    pair.position->enabled()->setRawValue(false);
    QVERIFY(!pair.manager.positionReceiver()->hasReceiver());
    pair.positionWorkers.finishRetired();
    QVERIFY(pair.runFor(PositionManager::RECOVERY_DELAY));
    QCOMPARE(pair.positionWorkers.count(), 1);
    QCOMPARE(pair.latitude(), kBase);
    QCOMPARE(pair.positions->selectedSourceName(), PositionManager::tr("GNSS receiver"));
}

void GPSManagerTest::_gcsSatellitesFollowReceiver()
{
    DualReceivers pair(Mode::ReceiverOnly);
    QVERIFY(pair.startBase());
    pair.baseWorkers.current()->satellites({.inView = 14, .used = 9});
    QCOMPARE(pair.positions->satellitesText(), QStringLiteral("9 used, 14 in view"));

    QVERIFY(pair.enablePosition());
    QVERIFY(pair.positions->satellitesText().isEmpty());
    pair.reporting = true;
    pair.report();
    const GPSSatelliteReport weak{.inView = 2, .used = 0, .satellites = {{.signalDbHz = 20}, {.signalDbHz = 30}}};
    pair.positionWorkers.current()->satellites(weak);
    QCOMPARE(pair.positions->satellitesText(), QStringLiteral("0 used, 2 in view; weak signal"));

    // A silent receiver's satellites are out of date.
    pair.reporting = false;
    QVERIFY(pair.runFor(GPSSourceHealth::FRESHNESS_TIMEOUT));
    QVERIFY(pair.positions->satellitesText().isEmpty());

    pair.positionWorkers.current()->satellites(weak);
    QVERIFY(!pair.positions->satellitesText().isEmpty());
    pair.position->enabled()->setRawValue(false);
    QCOMPARE(pair.positions->satellitesText(), QStringLiteral("9 used, 14 in view"));
    pair.positionWorkers.finishRetired();
}

void GPSManagerTest::_positionReceiverOnlyTakesCorrections()
{
    DualReceivers pair;
    QVERIFY(pair.startBase());
    QVERIFY(pair.enablePosition());
    auto* const receiver = pair.manager.positionReceiver();
    QVERIFY(!receiver->forwardingCorrections());
    pair.positionWorkers.current()->input(GPSInputProblem::CorrectionsOnly);
    QVERIFY(receiver->errorMessage().contains(QStringLiteral("GGA")));
    pair.positionWorkers.current()->input(GPSInputProblem::None);
    QVERIFY(receiver->errorMessage().isEmpty());

    const auto frame = GPSTest::rtcmMessage(1005, 20);
    const auto* const corrections = pair.manager.corrections();
    pair.positionWorkers.current()->rtcm(frame, pair.scheduler.nowMs());
    QVERIFY(pair.scheduler.advanceBy(1s));
    QCOMPARE(corrections->state(), GPSCorrectionManager::State::Waiting);
    // The base's corrections also make the position receiver a rover.
    QSignalSpy sent(pair.positionWorkers.current(), &GPSReceiverWorker::correctionQueued);
    pair.baseWorkers.current()->rtcm(frame, pair.scheduler.nowMs());
    QCOMPARE(sent.size(), 1);
    QVERIFY(pair.scheduler.advanceBy(1s));
    QCOMPARE(corrections->state(), GPSCorrectionManager::State::Fresh);
}

void GPSManagerTest::_receiverStartsVehicleOnlyNtrip_data()
{
    QTest::addColumn<bool>("sendCorrections");
    QTest::newRow("takes-corrections") << true;
    QTest::newRow("position-only") << false;
}

void GPSManagerTest::_receiverStartsVehicleOnlyNtrip()
{
    QFETCH(bool, sendCorrections);
    DualReceivers pair;
    pair.position->sendCorrections()->setRawValue(sendCorrections);
    auto* const ntrip = pair.manager.ntrip();
    const GPSTest::NTRIPAttempts attempts(*ntrip, true);
    ntrip->setConfiguration(GPSTest::vehicleGateConfiguration());
    QVERIFY(pair.startBase());
    QCOMPARE(ntrip->statusMessage(), GPSTest::kWaitingForVehicle);

    // The base gives corrections and takes none; only the position receiver can want them.
    QVERIFY(pair.enablePosition());
    QCOMPARE(attempts.hosts.size(), sendCorrections ? 1 : 0);
    QCOMPARE(ntrip->connectionStatus(), sendCorrections ? NTRIPManager::ConnectionStatus::Connected : NTRIPManager::ConnectionStatus::Reconnecting);

    pair.position->enabled()->setRawValue(false);
    QVERIFY(pair.runFor(GPSTest::VEHICLE_HOLD));
    QCOMPARE(ntrip->statusMessage(), GPSTest::kWaitingForVehicle);
}

void GPSManagerTest::_positionReceiverReconnects_data()
{
    positionModes();
}

void GPSManagerTest::_positionReceiverReconnects()
{
    QFETCH(Mode, mode);
    QFETCH(double, silent);
    DualReceivers pair(mode);
    QVERIFY(pair.startBase());
    QVERIFY(pair.enablePosition());
    pair.reporting = true;
    QVERIFY(pair.runFor(PositionManager::RECOVERY_DELAY));
    QCOMPARE(pair.latitude(), kPosition);

    pair.reporting = false;
    expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("session ended")));
    pair.positionWorkers.current()->fail(GPSConnectionError::DeviceError);
    verifyExpectedLogMessage();
    pair.positionWorkers.finishRetired();
    pair.report();
    QCOMPARE(pair.latitude(), silent);
    QVERIFY(pair.scheduler.advanceBy(GPSReceiver::POLL_INTERVAL));
    QCOMPARE(pair.positionWorkers.count(), 2);
    pair.positionWorkers.current()->ready();
    pair.reporting = true;
    QVERIFY(pair.runFor(PositionManager::RECOVERY_DELAY));
    QCOMPARE(pair.latitude(), kPosition);
    QCOMPARE(pair.baseWorkers.count(), 1);
    QVERIFY(!pair.published.contains(kBase));
}

void GPSManagerTest::_positionReceiverGga_data()
{
    positionModes();
}

void GPSManagerTest::_positionReceiverGga()
{
    QFETCH(Mode, mode);
    QFETCH(double, silent);
    DualReceivers pair(mode);
    QVERIFY(pair.startBase());
    QVERIFY(pair.enablePosition());
    pair.reporting = true;
    QVERIFY(pair.runFor(PositionManager::RECOVERY_DELAY));

    using Source = NTRIPGgaReporter::PositionSource;
    auto* const ntrip = pair.manager.ntrip();
    const QPointer<GPSTest::MockNTRIPTransport> caster = GPSTest::injectMockTransport(*ntrip, true);
    auto stream = GPSTest::mockCasterConfiguration();
    stream.connection.host = QStringLiteral("127.0.0.1");
    stream.gga = {.source = Source::RTKReceiver, .interval = 1s};
    ntrip->setConfiguration(stream);

    // The caster sends once per interval, offset from the fixes by the settings debounce. Account for every
    // message, including those sent while a source is going stale or recovering.
    qsizetype checked = 0;
    const auto checkInterval = [&](double expected) {
        pair.report();
        QVERIFY(pair.scheduler.advanceBy(stream.gga.interval));
        QVERIFY(caster);
        QCOMPARE(caster->startCount, 1);
        if (qIsNaN(expected)) {
            QVERIFY(ntrip->ggaSource().isEmpty());
        } else {
            caster->verifyGga(checked++, QGeoCoordinate(expected, 8));
        }
        QCOMPARE(caster->sentNmea.size(), checked);
    };
    checkInterval(kBase);
    QCOMPARE(pair.latitude(), kPosition);
    stream.gga.source = Source::GCSPosition;
    ntrip->setConfiguration(stream);
    checkInterval(kPosition);

    pair.reporting = false;
    for (auto age = stream.gga.interval; age < GPSSourceHealth::FRESHNESS_TIMEOUT; age += stream.gga.interval) {
        checkInterval(kPosition);
    }
    checkInterval(silent);
    const auto recover = [&] {
        pair.reporting = true;
        if (mode == Mode::Automatic) {
            for (auto elapsed = 0ms; elapsed < PositionManager::RECOVERY_DELAY; elapsed += stream.gga.interval) {
                checkInterval(kDevice);
            }
        }
        checkInterval(kPosition);
    };
    recover();

    pair.reporting = false;
    expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("session ended")));
    pair.positionWorkers.current()->fail(GPSConnectionError::DeviceError);
    verifyExpectedLogMessage();
    pair.positionWorkers.finishRetired();
    checkInterval(silent);
    QCOMPARE(pair.positionWorkers.count(), 2);
    pair.positionWorkers.current()->ready();
    recover();
    QVERIFY(!pair.published.contains(kBase));

    pair.reporting = false;
    pair.position->enabled()->setRawValue(false);
    checkInterval(kBase);
}

void GPSManagerTest::_sharedBluetoothDiscovery()
{
    ManualScheduler scheduler;
    GPSManager manager(nullptr, &scheduler);
    auto* const discovery = manager.receiver()->bluetoothDiscovery();
    QCOMPARE(discovery != nullptr, manager.receiver()->bluetoothSupported());
    QCOMPARE(manager.positionReceiver()->bluetoothDiscovery(), discovery);
}

void GPSManagerTest::_distinctReceiverEndpoints_data()
{
    QTest::addColumn<QString>("host");
    QTest::addColumn<QString>("equivalentHost");
    QTest::addColumn<QString>("differentHost");
    QTest::newRow("tcp-host-case-insensitive") << QStringLiteral("rtk.test") << QStringLiteral("RTK.TEST") << QStringLiteral("position.test");
    QTest::newRow("tcp-ipv6") << QStringLiteral("::1") << QStringLiteral("0:0:0:0:0:0:0:1") << QStringLiteral("::2");
    QTest::newRow("tcp-ipv6-scope") << QStringLiteral("fe80::1%2") << QStringLiteral("fe80:0:0:0:0:0:0:1%2") << QStringLiteral("fe80::1%3");
    QTest::newRow("tcp-ipv4-mapped") << QStringLiteral("192.0.2.1") << QStringLiteral("::ffff:192.0.2.1") << QStringLiteral("192.0.2.2");
    QTest::newRow("udp-listener") << QString() << QString() << QString();
}

void GPSManagerTest::_distinctReceiverEndpoints()
{
    QFETCH(QString, host);
    QFETCH(QString, equivalentHost);
    QFETCH(QString, differentHost);
    ManualScheduler scheduler;
    GPSManager manager(nullptr, &scheduler);
    GPSReceiver* const main = manager.receiver();
    GPSReceiver* const position = manager.positionReceiver();
    GPSTest::ScriptedReceiverWorkerFactory workers;
    main->setWorkerFactory(workers.workerFactory());
    position->setWorkerFactory(workers.workerFactory());
    auto config = GPSTest::receiverConfiguration(GPSTest::kPassiveManufacturer);
    const bool tcp = !host.isEmpty();
    if (tcp) {
        GPSTest::useTcp(config);
        config.tcpHost = host;
    } else {
        config.connectionType = RTKSettings::Udp;
    }
    main->setConfiguration(config);
    QVERIFY(main->connectReceiver());
    auto other = config;
    other.tcpHost = equivalentHost;
    other.forwardReceiverRtcm = false;
    other.autoConnect = true;
    position->setConfiguration(other);
    QVERIFY(!position->connectReceiver());
    QVERIFY(!position->errorMessage().isEmpty());

    // Changing the saved port or transport leaves the current session on its original endpoint.
    auto edited = config;
    ++edited.tcpPort;
    ++edited.udpPort;
    main->setConfiguration(edited);
    QVERIFY(!position->connectReceiver());
    edited.connectionType = tcp ? RTKSettings::Udp : RTKSettings::Tcp;
    main->setConfiguration(edited);
    QVERIFY(!position->connectReceiver());
    main->setConfiguration(config);
    main->disconnectReceiver();
    workers.finishRetired();

    // The enabled position receiver reserves the endpoint even while disconnected.
    QVERIFY(!main->connectReceiver());
    QVERIFY(!main->errorMessage().isEmpty());
    QVERIFY(position->connectReceiver());
    QCOMPARE(workers.count(), 2);
    if (tcp) {
        QCOMPARE(position->activeEndpoint(), equivalentHost + u':' + QString::number(other.tcpPort));
    }

    // While the position session is active, its new settings alone do not reserve another port.
    edited = other;
    ++edited.tcpPort;
    ++edited.udpPort;
    position->setConfiguration(edited);
    QVERIFY(!main->connectReceiver());
    main->setConfiguration(edited);
    QVERIFY(main->connectReceiver());
    QCOMPARE(workers.count(), 3);
    if (tcp) {
        main->disconnectReceiver();
        workers.finishRetired();
        config.tcpHost = differentHost;
        main->setConfiguration(config);
        QVERIFY(main->connectReceiver());
    }
    manager.shutdown();
    QVERIFY(!position->hasReceiver());
}

void GPSManagerTest::_discoveryLeavesPositionReceiverDevice()
{
#ifdef QGC_NO_SERIAL_LINK
    QSKIP("Receivers are discovered on serial devices");
#else
    using namespace std::chrono_literals;
    SettingsManager* const settings = SettingsManager::instance();
    RTKSettings* const rtk = settings->rtkSettings();
    PositionReceiverSettings* const position = settings->positionReceiverSettings();
    settings->ntripSettings()->ntripServerConnectEnabled()->setRawValue(false);
    // A configured base without a saved device connects the RTK receiver it finds on USB, and configures it.
    rtk->receiverRole()->setRawValue(RTKSettings::ConfiguredBase);
    rtk->baseReceiverManufacturers()->setRawValue(gpsReceiverManufacturerForType(GPSType::ublox));
    rtk->connectionType()->setRawValue(RTKSettings::Serial);
    rtk->serialDevice()->setRawValue(QString());
    rtk->autoConnect()->setRawValue(true);
    position->connectionType()->setRawValue(RTKSettings::Serial);
    position->serialDevice()->setRawValue(QStringLiteral("/test/position"));
    position->enabled()->setRawValue(true);
    // Both receivers are RTK receivers on USB. The position receiver's has two serial interfaces and is listed
    // first, so discovery would take it.
    SerialPortManager::Port positionFirst = GPSTest::rtkPort(QStringLiteral("/test/position-first"));
    SerialPortManager::Port positionSaved = GPSTest::rtkPort(QStringLiteral("/test/position"));
    positionSaved.stableName = QStringLiteral("usb:1546:01a9:position");
    positionFirst.physicalDeviceId = positionSaved.physicalDeviceId = QStringLiteral("5446:425:position");
    const SerialPortManager::Port base = GPSTest::rtkPort(QStringLiteral("/test/base"));
    GPSTest::TestSerialPorts ports({positionFirst, positionSaved, base});
    ManualScheduler scheduler;
    GPSManager manager(nullptr, &scheduler, &ports.manager);
    manager.positionManager()->setPlatformSourceFactory([](QObject* parent) {
        auto* const source = new GPSTest::PositionSource;
        source->setParent(parent);
        return source;
    });
    GPSTest::ScriptedReceiverWorkerFactory baseWorkers;
    GPSTest::ScriptedReceiverWorkerFactory positionWorkers;
    manager.receiver()->setWorkerFactory(baseWorkers.workerFactory());
    manager.positionReceiver()->setWorkerFactory(positionWorkers.workerFactory());
    manager.init();
    // A newly listed device settles before discovery opens it.
    const auto settle = [&scheduler]() { return scheduler.advanceBy(SerialPortManager::NEW_PORT_SETTLE_DELAY + 2 * GPSReceiver::POLL_INTERVAL); };

    // The user disconnected the position receiver, so nothing holds its device: discovery still leaves it, and
    // its other interface, alone.
    manager.positionReceiver()->disconnectReceiver();
    QVERIFY(settle());
    QCOMPARE(positionWorkers.count(), 0);
    QCOMPARE(baseWorkers.count(), 1);
    QCOMPARE(manager.receiver()->activeEndpoint(), QStringLiteral("/test/base"));

    // The position receiver connects its device as a receiver that is sent nothing.
    QVERIFY(manager.positionReceiver()->connectReceiver());
    QCOMPARE(positionWorkers.current()->type(), GPSType::passive);
    QCOMPARE(manager.positionReceiver()->activeEndpoint(), QStringLiteral("/test/position"));

    // Once the receiver answers, its stable name follows it to a new port, even if another device takes the old one.
    positionWorkers.current()->ready();
    QCOMPARE(position->serialDevice()->rawValue().toString(), positionSaved.stableName);
    ports.plug({base});
    positionWorkers.finishRetired();
    const auto replacement = GPSTest::serialPort(positionSaved.systemLocation);
    positionSaved.systemLocation = QStringLiteral("/test/replugged");
    positionSaved.portName = QStringLiteral("replugged");
    ports.plug({replacement, positionFirst, positionSaved, base});
    QVERIFY(settle());
    QCOMPARE(positionWorkers.count(), 2);
    QCOMPARE(manager.positionReceiver()->activeEndpoint(), positionSaved.systemLocation);
    QCOMPARE(positionWorkers.current()->type(), GPSType::passive);
    positionWorkers.current()->ready();
    QCOMPARE(baseWorkers.count(), 1);

    // Turning off positioning does not give discovery either interface of the receiver.
    position->enabled()->setRawValue(false);
    positionWorkers.finishRetired();
    ports.plug({positionFirst, positionSaved});
    baseWorkers.finishRetired();
    QVERIFY(settle());
    QCOMPARE(baseWorkers.count(), 1);
    QVERIFY(!manager.receiver()->hasReceiver());
    position->connectionType()->setRawValue(RTKSettings::Tcp);
    QVERIFY(settle());
    QCOMPARE(baseWorkers.count(), 1);

    // A second receiver can make the saved name ambiguous. Neither candidate is safe to configure.
    auto twin = GPSTest::rtkPort(QStringLiteral("/test/twin"));
    twin.stableName = positionSaved.stableName;
    ports.plug({twin, positionSaved});
    QVERIFY(settle());
    QCOMPARE(baseWorkers.count(), 1);

    // Forgetting the saved device releases it for discovery.
    ports.plug({positionFirst, positionSaved});
    position->serialDevice()->setRawValue(QString());
    QVERIFY(settle());
    QCOMPARE(baseWorkers.count(), 2);
    QCOMPARE(manager.receiver()->activeEndpoint(), QStringLiteral("/test/position-first"));
#endif
}

void GPSManagerTest::_startBaseAtSite()
{
    DualReceivers pair;
    auto* const rtk = SettingsManager::instance()->rtkSettings();
    for (Fact* const fact : {rtk->savedBaseSites(), rtk->fixedBasePositionLatitude(), rtk->fixedBasePositionLongitude(), rtk->fixedBasePositionAltitude(),
                             rtk->fixedBasePositionAccuracy(), rtk->fixedBaseAntennaHeight()}) {
        fact->setRawValue(fact->rawDefaultValue());
    }
    rtk->receiverRole()->setRawValue(RTKSettings::Passive);
    const QString site = QStringLiteral("Field");
    QVERIFY(rtk->saveBaseSite({.name = site, .latitude = kBase, .longitude = 8, .altitude = 500, .accuracy = 0.05}));
    QVERIFY(pair.scheduler.advanceBy(GPSReceiver::POLL_INTERVAL));
    QCOMPARE(pair.baseWorkers.count(), 1);
    QCOMPARE(pair.baseWorkers.current()->type(), GPSType::passive);
    pair.baseWorkers.current()->ready();

    // Without the site or a way to configure the receiver, everything stays as it was.
    QVERIFY(!pair.manager.startBaseAtSite(QStringLiteral("Other")));
    rtk->connectionType()->setRawValue(RTKSettings::Udp);
    QVERIFY(!pair.manager.startBaseAtSite(site));
    rtk->connectionType()->setRawValue(RTKSettings::Tcp);
    QCOMPARE(rtk->receiverRole()->rawValue().toInt(), static_cast<int>(RTKSettings::Passive));
    QCOMPARE(rtk->fixedBasePosition().latitude, 0.0);
    QVERIFY(pair.manager.receiver()->hasReceiver());

    // The base starts once the passive session has released its connection.
    QVERIFY(pair.manager.startBaseAtSite(site));
    QCOMPARE(rtk->receiverRole()->rawValue().toInt(), static_cast<int>(RTKSettings::ConfiguredBase));
    QVERIFY(!pair.manager.receiver()->hasReceiver());
    pair.baseWorkers.finishRetired();
    QTRY_COMPARE(pair.baseWorkers.count(), 2);
    QCOMPARE(pair.baseWorkers.current()->type(), GPSType::ublox);
    const auto* const fixed = std::get_if<GPSBaseStationConfig::Fixed>(&pair.baseWorkers.current()->capturedConfig().base.mode);
    QVERIFY(fixed);
    QCOMPARE(fixed->position.latitudeDegrees, kBase);
    QCOMPARE(fixed->position.altitudeMeters, 500.0);

    // Disconnecting before then cancels the start.
    pair.baseWorkers.current()->ready();
    QVERIFY(!pair.manager.baseStartFailed());
    QVERIFY(pair.manager.startBaseAtSite(site));
    pair.manager.receiver()->disconnectReceiver();
    pair.baseWorkers.finishRetired();
    QCoreApplication::processEvents();
    QCOMPARE(pair.baseWorkers.count(), 2);

    // A receiver that cannot be a base goes back to being passive.
    rtk->receiverRole()->setRawValue(RTKSettings::Passive);
    QVERIFY(pair.manager.receiver()->connectReceiver());
    pair.baseWorkers.current()->ready();
    QSignalSpy failures(&pair.manager, &GPSManager::baseStartFailedChanged);
    QVERIFY(pair.manager.startBaseAtSite(site));
    pair.baseWorkers.finishRetired();
    QTRY_COMPARE(pair.baseWorkers.count(), 4);
    QVERIFY(!pair.manager.baseStartFailed());
    expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("detection failed")));
    pair.baseWorkers.current()->fail(GPSConnectionError::DetectionFailed);
    verifyExpectedLogMessage();
    QVERIFY(pair.manager.baseStartFailed());
    pair.baseWorkers.finishRetired();
    pair.manager.returnToPassive();
    QCOMPARE(rtk->receiverRole()->rawValue().toInt(), static_cast<int>(RTKSettings::Passive));
    QVERIFY(!pair.manager.baseStartFailed());
    QTRY_COMPARE(pair.baseWorkers.count(), 5);
    QCOMPARE(pair.baseWorkers.current()->type(), GPSType::passive);
    QCOMPARE(failures.size(), 2);

    // A base that has started can lose its connection later, which does not mean that the receiver cannot be one.
    pair.baseWorkers.current()->ready();
    QVERIFY(pair.manager.startBaseAtSite(site));
    pair.baseWorkers.finishRetired();
    QTRY_COMPARE(pair.baseWorkers.count(), 6);
    pair.baseWorkers.current()->ready();
    expectLogMessage("GPS.Receiver.GPSReceiver", QtWarningMsg, QRegularExpression(QStringLiteral("session ended")));
    pair.baseWorkers.current()->fail(GPSConnectionError::DeviceError);
    verifyExpectedLogMessage();
    QVERIFY(!pair.manager.receiver()->hasReceiver());
    QCOMPARE(failures.size(), 2);
}

void GPSManagerTest::_vehicleGpsTracking()
{
    ManualScheduler scheduler;
    NTRIPVehicleGgaSource source(&scheduler);
    Vehicle first(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    Vehicle second(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    const auto report = [](Vehicle& vehicle, uint8_t fixType, uint8_t satellites = 17) {
        vehicle.gpsFactGroup()->handleMessage(
            &vehicle,
            GPSTest::gpsRawMessage({.latitudeE7 = 470000000, .longitudeE7 = 80000000, .altitudeMm = 123456, .fixType = fixType, .eph = 120, .satellitesVisible = satellites}));
    };
    const auto observation = [&source]() { return source.gpsObservation(); };

    source.setVehicle(&first);
    report(second, GPS_FIX_TYPE_RTK_FIXED);
    QVERIFY(!observation());
    report(first, GPS_FIX_TYPE_RTK_FIXED);
    auto accepted = observation();
    QVERIFY(accepted);
    QCOMPARE(accepted->position.coordinate(), QGeoCoordinate(47, 8, 123.456));
    QCOMPARE(accepted->altitudeDatum, GPSAltitudeDatum::MeanSeaLevel);
    QCOMPARE(accepted->fixQuality, GPSObservation::FixQuality::RTKFixed);
    QCOMPARE(accepted->horizontalDop, 1.2);
    QCOMPARE(accepted->satellitesUsed, 17);
    report(first, GPS_FIX_TYPE_RTK_FIXED, UINT8_MAX);
    accepted = observation();
    QVERIFY(accepted);
    QVERIFY(!accepted->satellitesUsed);

    // Reports go stale without an update, and a report without a fix is not used.
    QVERIFY(scheduler.advanceBy(GPSSourceHealth::FRESHNESS_TIMEOUT - std::chrono::milliseconds(1)));
    QVERIFY(observation());
    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(1)));
    QVERIFY(!observation());
    report(first, GPS_FIX_TYPE_3D_FIX);
    QVERIFY(observation());
    report(first, GPS_FIX_TYPE_NO_FIX);
    QVERIFY(!observation());

    report(first, GPS_FIX_TYPE_3D_FIX);
    source.setVehicle(&second);
    QVERIFY(!observation());
    report(second, GPS_FIX_TYPE_3D_FIX);
    QVERIFY(observation());
    source.setVehicle(nullptr);
    QVERIFY(!observation());
}

void GPSManagerTest::_vehicleEstimateTracking()
{
    ManualScheduler scheduler;
    NTRIPVehicleGgaSource source(&scheduler);
    Vehicle first(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    Vehicle second(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    const QGeoCoordinate coordinate(47.3977, 8.5456, 450.0);
    const auto report = [](Vehicle& vehicle, const QGeoCoordinate& position) {
        mavlink_message_t message;
        (void) mavlink_msg_global_position_int_pack_chan(1, MAV_COMP_ID_AUTOPILOT1, MAVLINK_COMM_0, &message, 0, qRound(position.latitude() * 1e7),
                                                         qRound(position.longitude() * 1e7), qRound(position.altitude() * 1000), 0, 0, 0, 0, 0);
        emit vehicle.mavlinkMessageReceived(message);
    };
    const QGeoCoordinate noPosition(0, 0, 450.0);
    const auto estimate = [&source]() { return source.estimateObservation(); };

    source.setVehicle(&first);
    report(second, coordinate);
    QVERIFY(!estimate());
    report(first, coordinate);
    auto observation = estimate();
    QVERIFY(observation);
    QCOMPARE(observation->position.coordinate(), coordinate);
    QCOMPARE(observation->altitudeDatum, GPSAltitudeDatum::MeanSeaLevel);
    QCOMPARE(observation->fixQuality, GPSObservation::FixQuality::Extrapolated);

    // ArduPilot's 0/0 report means the vehicle has no position.
    report(first, noPosition);
    QVERIFY(!estimate());

    report(first, coordinate);
    QVERIFY(scheduler.advanceBy(GPSSourceHealth::FRESHNESS_TIMEOUT));
    QVERIFY(!estimate());

    // Switching vehicles drops the previous estimate and ignores the new vehicle's earlier reports.
    report(first, coordinate);
    QVERIFY(estimate());
    source.setVehicle(&second);
    QVERIFY(!estimate());
    report(first, coordinate);
    QVERIFY(!estimate());
    report(second, coordinate);
    QVERIFY(estimate());

    source.setVehicle(nullptr);
    QVERIFY(!estimate());
}

void GPSManagerTest::_groundStationGgaAltitude_data()
{
    QTest::addColumn<GPSAltitudeDatum>("datum");
    QTest::addColumn<QByteArray>("altitude");
    QTest::addColumn<QByteArray>("separation");
    const double geoid = geoidHeight(QGeoCoordinate(47, 8)).value_or(qQNaN());
    const auto geoidText = QByteArray::number(geoid, 'f', 1);
    QTest::newRow("mean-sea-level") << GPSAltitudeDatum::MeanSeaLevel << QByteArray("450.0") << geoidText;
    QTest::newRow("ellipsoid") << GPSAltitudeDatum::Ellipsoid << QByteArray::number(450 - geoid, 'f', 1) << geoidText;
    QTest::newRow("unknown") << GPSAltitudeDatum::Unknown << QByteArray() << QByteArray();
}

void GPSManagerTest::_groundStationGgaAltitude()
{
    QFETCH(GPSAltitudeDatum, datum);
    QFETCH(QByteArray, altitude);
    QFETCH(QByteArray, separation);
    GPSTest::PositionSource source;
    GPSManager manager;
    PositionManager* const groundStation = manager.positionManager();
    const GPSTest::ScopedPositionSource binding(*groundStation, source, datum);
    QGeoPositionInfo fix(QGeoCoordinate(47, 8, 450), QDateTime::currentDateTimeUtc());
    fix.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
    fix.setAttribute(QGeoPositionInfo::VerticalAccuracy, 1);
    source.publish(fix);

    NTRIPManager* const ntrip = manager.ntrip();
    manager._initGgaSources();
    auto configuration = GPSTest::mockCasterConfiguration();
    configuration.gga.source = NTRIPGgaReporter::PositionSource::GCSPosition;
    ntrip->setConfiguration(configuration);
    auto* transport = GPSTest::injectMockTransport(*ntrip, true);
    ntrip->init();
    QCOMPARE(ntrip->connectionStatus(), NTRIPManager::ConnectionStatus::Connected);
    QCOMPARE(transport->sentNmea.size(), 1);
    const auto fields = transport->sentNmea.first().split(',');
    QCOMPARE(fields.size(), 15);
    QCOMPARE(fields.at(NMEA::Field::GGA_ALTITUDE), altitude);
    QCOMPARE(fields.at(NMEA::Field::GGA_GEOID_SEPARATION), separation);
}

void GPSManagerTest::_qmlServicesAvailableBeforeInit()
{
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> root = engine.create(QByteArray(R"(
        import QtQml
        import QGroundControl
        QtObject {
            readonly property GPSManager gps: QGroundControl.gpsManager
            readonly property GPSCorrectionManager corrections: gps.corrections
            readonly property var vehicleBytes: corrections.vehicleBytesSubmitted
            readonly property GPSReceiverFactGroup baseFacts: gps.receiver.facts
            readonly property GPSReceiverFactGroup positionFacts: gps.positionReceiver.facts
        }
    )"));
    QVERIFY2(root, qPrintable(engine.lastError()));
    GPSCorrectionManager* const corrections = GPSManager::instance()->corrections();
    QCOMPARE(root->property("corrections").value<GPSCorrectionManager*>(), corrections);
    QVERIFY(root->property("vehicleBytes").isValid());
    QCOMPARE(root->property("vehicleBytes").toULongLong(), corrections->vehicleBytesSubmitted());
    QCOMPARE(root->property("baseFacts").value<FactGroup*>(), GPSManager::instance()->receiver()->facts());
    QCOMPARE(root->property("positionFacts").value<FactGroup*>(), GPSManager::instance()->positionReceiver()->facts());
}

UT_REGISTER_TEST(GPSManagerTest)
