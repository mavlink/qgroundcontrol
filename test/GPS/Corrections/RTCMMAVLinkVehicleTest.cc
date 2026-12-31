#include "RTCMMAVLinkVehicleTest.h"

#include <memory>

#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QTimer>
#include <QtCore/QtEndian>
#include <QtGui/QColor>

#include "GPSCorrectionManager.h"
#include "GPSCorrectionSettings.h"
#include "GPSManager.h"
#include "GPSSettingsBindings.h"
#include "GPSVehicleBindings.h"
#include "LinkConfiguration.h"
#include "LinkManager.h"
#include "LogReplayLink.h"
#include "MAVLinkLib.h"
#include "MAVLinkProtocol.h"
#include "MockConfiguration.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "NTRIP/Support/NTRIPTestBase.h"
#include "NTRIPVehicleGgaSource.h"
#include "Protocols/Support/ProtocolTestPackets.h"
#include "QGCPalette.h"
#include "Qml/Support/GPSBaseStationMapFixture.h"
#include "QmlObjectListModel.h"
#include "RTCMMAVLink.h"
#include "SettingsManager.h"
#include "Support/GPSQmlTestHelpers.h"
#include "Support/GPSTestHelpers.h"
#include "Vehicle.h"
#include "VehicleGPSFactGroup.h"
#include "VehicleLinkManager.h"
#include "VehicleRTCMOutputs.h"

#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID) && !defined(QGC_NO_SERIAL_LINK)
#define QGC_TEST_SLOW_SERIAL_LINK
#include "ManualScheduler.h"
#include "SerialLink.h"
#include "Transport/Support/PseudoTerminal.h"
#endif

using namespace std::chrono_literals;

#ifdef QGC_TEST_SLOW_SERIAL_LINK
namespace {

/// A telemetry radio that takes bytes from QGC at the serial line's rate, on a simulated clock.
class SlowRadio
{
public:
    static constexpr int BAUD = 57600;
    static constexpr std::chrono::milliseconds STEP{100};

    explicit SlowRadio(ManualScheduler& scheduler)
        : _scheduler(scheduler)
    {}

    GPSTest::PseudoTerminal terminal;

    void attach(SerialLink* link)
    {
        _link = link;
        (void) QObject::connect(link, &LinkInterface::bytesSent, &_context, [this](LinkInterface*, const QByteArray& data) { _sent += data.size(); });
    }

    /// Takes what the line carries in one step, then hands each message it completes to @a received.
    bool step(const std::function<void(const mavlink_message_t&)>& received)
    {
        // Count everything QGC has written to the port so far.
        if (!QMetaObject::invokeMethod(const_cast<QSerialPort*>(_link->port()), [] {}, Qt::BlockingQueuedConnection)) {
            return false;
        }
        GPSTest::deliverQueuedCalls();
        const qsizetype size = (std::min) (BYTES_PER_STEP, _sent - _taken);
        const QByteArray bytes = terminal.read(size, TestTimeout::mediumDuration());
        _taken += bytes.size();
        if (bytes.size() != size || !_scheduler.advanceBy(STEP)) {
            return false;
        }
        for (const char byte : bytes) {
            mavlink_message_t message{};
            mavlink_status_t status{};
            if (mavlink_frame_char_buffer(&_buffer, &_status, static_cast<uint8_t>(byte), &message, &status) == MAVLINK_FRAMING_OK) {
                received(message);
            }
        }
        return true;
    }

private:
    /// Each byte takes ten bits on the line.
    static constexpr qsizetype BYTES_PER_STEP = BAUD / 10 * STEP.count() / 1000;

    ManualScheduler& _scheduler;
    SerialLink* _link = nullptr;
    qsizetype _sent = 0;
    qsizetype _taken = 0;
    mavlink_message_t _buffer{};
    mavlink_status_t _status{};
    /// Last, so the link stops counting before the counters go.
    QObject _context;
};

/// The first byte of the epoch time in an observation's payload.
constexpr int EPOCH_TIME_OFFSET = 3;

/// The frames a four-constellation, dual-frequency base sends each epoch. The GPS frame carries @a epoch.
QList<QByteArray> baseEpoch(quint8 epoch)
{
    // MAVLink trims trailing zeros, so these have the size of an MSM7 frame without its zero-filled measurements.
    const auto msm7 = [epoch](uint16_t messageId, int satellites) {
        const auto size = GPSTest::rtcmMsmFrame(messageId, {.satelliteMask = GPSTest::rtcmMsmSatellites(satellites), .signalMask = 0x80800000}).size();
        QByteArray payload = GPSTest::rtcmMessage(messageId, static_cast<int>(size) - 8).sliced(3, size - 6);
        payload[EPOCH_TIME_OFFSET] = static_cast<char>(epoch);
        return GPSTest::rtcmBytes(payload);
    };
    return {GPSTest::rtcmStation1005(), msm7(1077, 10), msm7(1087, 8), msm7(1097, 8), msm7(1127, 10), GPSTest::rtcmMessage(1230, 6)};
}

/// The epoch of a base's GPS frame, from the fragment that starts it.
std::optional<quint8> gpsEpoch(const mavlink_message_t& message)
{
    if (message.msgid != MAVLINK_MSG_ID_GPS_RTCM_DATA) {
        return {};
    }
    mavlink_gps_rtcm_data_t rtcm{};
    mavlink_msg_gps_rtcm_data_decode(&message, &rtcm);
    const bool firstFragment = ((rtcm.flags >> 1) & 0x3) == 0;
    const int messageId = (rtcm.data[3] << 4) | (rtcm.data[4] >> 4);
    return firstFragment && rtcm.data[0] == 0xd3 && messageId == 1077 ? std::optional<quint8>(rtcm.data[3 + EPOCH_TIME_OFFSET]) : std::nullopt;
}

}  // namespace
#endif

void RTCMMAVLinkVehicleTest::_admissionFollowsLinkLifetime()
{
    auto* vehicle = createMockLinkAndWaitForVehicle();
    QVERIFY(vehicle);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle->isInitialConnectComplete(), TestTimeout::mediumMs());
    RTCMMAVLink sender;
    QVERIFY(sender.outputs().isEmpty());
    VehicleRTCMOutputs::bind(&sender);
    const auto destinations = sender.outputs();
    QCOMPARE(destinations.size(), 1);

    const GPSRTCMPacket packet{0, QByteArray(RTCMMAVLinkPacket::kFragmentLen, 'R')};
    QVERIFY(destinations.first().send(packet));
    expectLogMessage("GPS.Corrections.RTCMMavlink", QtWarningMsg, QRegularExpression(QStringLiteral("RTCM packet exceeds MAVLink payload limit")));
    QVERIFY(!destinations.first().send({0, packet.data + 'R'}));
    verifyExpectedLogMessage();

    disconnectAllLinks();
    QVERIFY(sender.outputs().isEmpty());
    QVERIFY(!destinations.first().send(packet));

    vehicle = createMockLinkAndWaitForVehicle(QStringLiteral("Replacement"));
    QVERIFY(vehicle);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle->isInitialConnectComplete(), TestTimeout::mediumMs());
    const auto replacement = sender.outputs();
    QCOMPARE(replacement.size(), 1);
    QVERIFY(replacement.first().send(packet));
    QVERIFY(!destinations.first().send(packet));
}

void RTCMMAVLinkVehicleTest::_highLatencyLinkExcluded()
{
    auto* vehicle = createMockLinkAndWaitForVehicle();
    QVERIFY(vehicle);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle->isInitialConnectComplete(), TestTimeout::mediumMs());
    const auto link = vehicle->vehicleLinkManager()->primaryLink().lock();
    QVERIFY(link && link->linkConfiguration());
    auto* mock = qobject_cast<MockLink*>(link.get());
    QVERIFY(mock);
    RTCMMAVLink sender;
    VehicleRTCMOutputs::bind(&sender);
    const auto previous = sender.outputs();
    QCOMPARE(previous.size(), 1);

    const QByteArray frame(100, 'R');
    link->linkConfiguration()->setHighLatency(true);
    QVERIFY(sender.outputs().isEmpty());
    QVERIFY(!previous.first().send({0, frame}));
    QCOMPARE(sender.submitToOutputs(frame, 0ms).bytes, 0ULL);

    link->linkConfiguration()->setHighLatency(false);
    QCOMPARE(sender.submitToOutputs(frame, 0ms).bytes, quint64(frame.size()));
    QTRY_COMPARE_WITH_TIMEOUT(mock->receivedMavlinkMessageCount(MAVLINK_MSG_ID_GPS_RTCM_DATA), 1, TestTimeout::mediumMs());
}

void RTCMMAVLinkVehicleTest::_mixedLatencyVehicles()
{
    auto* first = createMockLinkAndWaitForVehicle(QStringLiteral("First"));
    QVERIFY(first);
    QTRY_VERIFY_WITH_TIMEOUT(first->isInitialConnectComplete(), TestTimeout::mediumMs());
    const auto firstLink = first->vehicleLinkManager()->primaryLink().lock();
    auto* firstMock = qobject_cast<MockLink*>(firstLink.get());
    QVERIFY(firstMock && firstLink->linkConfiguration());

    const auto [second, secondMock] = createAdditionalMockVehicle(QStringLiteral("Second"));
    QVERIFY(second && second != first && secondMock);
    auto* vehicles = MultiVehicleManager::instance();
    QCOMPARE(vehicles->activeVehicle(), first);

    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    const QVariantMap inputs{{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())}};
    auto indicator = engine.create(GPSTest::sourceQmlUrl(QStringLiteral("Toolbar/GPSIndicator.qml")), inputs);
    QVERIFY2(indicator, qPrintable(engine.lastError()));
    auto page = engine.create(GPSTest::sourceQmlUrl(QStringLiteral("Toolbar/GPSIndicatorPage.qml")), inputs);
    QVERIFY2(page, qPrintable(engine.lastError()));
    auto* label = indicator->findChild<QQuickItem*>(QStringLiteral("gpsCorrectionsLabel"));
    auto* warning = page->findChild<QQuickItem*>(QStringLiteral("correctionsHighLatencyWarning"));
    QVERIFY(label && warning);

    const QGCPalette palette;
    auto* corrections = GPSManager::instance()->corrections();
    const auto source = corrections->openSource(GPSCorrectionSettings::Ntrip, {});
    firstLink->linkConfiguration()->setHighLatency(true);
    QTRY_COMPARE_WITH_TIMEOUT(corrections->state(), GPSCorrectionManager::State::Waiting, TestTimeout::shortMs());
    QVERIFY(!warning->isVisible());

    const auto frame = GPSTest::rtcmMessage(1077);
    const auto submitted = corrections->vehicleBytesSubmitted();
    source->submit(frame, GPSTest::nowMs());
    QCOMPARE(corrections->vehicleBytesSubmitted() - submitted, quint64(frame.size()));
    QTRY_COMPARE_WITH_TIMEOUT(secondMock->receivedMavlinkMessageCount(MAVLINK_MSG_ID_GPS_RTCM_DATA), 1, TestTimeout::mediumMs());
    QCOMPARE(firstMock->receivedMavlinkMessageCount(MAVLINK_MSG_ID_GPS_RTCM_DATA), 0);
    QTRY_COMPARE_WITH_TIMEOUT(corrections->state(), GPSCorrectionManager::State::Fresh, TestTimeout::shortMs());
    // Isolate the high-latency warning from the warning for a vehicle still waiting for RTK.
    first->gpsFactGroup()->setLiveUpdates(true);
    first->gpsFactGroup()->handleMessage(first, GPSTest::gpsRawMessage({.fixType = GPS_FIX_TYPE_RTK_FIXED}));
    QVERIFY(warning->isVisible());
    QVERIFY(label->isVisible());
    QCOMPARE(label->property("color").value<QColor>(), palette.colorOrange());

    firstLink->linkConfiguration()->setHighLatency(false);
    QVERIFY(!warning->isVisible());
    QCOMPARE(label->property("color").value<QColor>(), palette.textPrimary());
    firstLink->linkConfiguration()->setHighLatency(true);
    QVERIFY(warning->isVisible());
    vehicles->setActiveVehicle(second);
    QTRY_COMPARE_WITH_TIMEOUT(vehicles->activeVehicle(), second, TestTimeout::shortMs());
    second->gpsFactGroup()->setLiveUpdates(true);
    second->gpsFactGroup()->handleMessage(second, GPSTest::gpsRawMessage({.fixType = GPS_FIX_TYPE_RTK_FIXED}));
    QVERIFY(!warning->isVisible());
    QCOMPARE(label->property("color").value<QColor>(), palette.textPrimary());
}

void RTCMMAVLinkVehicleTest::_primaryLinkLatencySwitch()
{
    auto* vehicle = createMockLinkAndWaitForVehicle(QStringLiteral("Regular"));
    QVERIFY(vehicle);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle->isInitialConnectComplete(), TestTimeout::mediumMs());
    auto* links = vehicle->vehicleLinkManager();
    const auto backup = createMockLink(QStringLiteral("Satellite"), true, vehicle->id());
    QVERIFY(backup);
    QTRY_VERIFY_WITH_TIMEOUT(links->containsLink(backup.get()), TestTimeout::mediumMs());
    QCOMPARE(links->primaryLinkName(), QStringLiteral("Regular"));

    GPSTest::QmlEngine engine;
    auto status = engine.create(GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Corrections/CorrectionsStatus.qml")));
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* warning = status->findChild<QQuickItem*>(QStringLiteral("correctionsHighLatencyWarning"));
    QVERIFY(warning);
    auto* corrections = GPSManager::instance()->corrections();
    const auto source = corrections->openSource(GPSCorrectionSettings::Ntrip, {});
    const auto frame = GPSTest::rtcmMessage(1077);
    source->submit(frame, GPSTest::nowMs());
    QTRY_COMPARE_WITH_TIMEOUT(corrections->state(), GPSCorrectionManager::State::Fresh, TestTimeout::shortMs());
    QVERIFY(!warning->isVisible());
    const auto submitted = corrections->vehicleBytesSubmitted();

    // Only the primary changes. Neither link's latency setting nor the active vehicle changes.
    links->setPrimaryLinkByName(QStringLiteral("Satellite"));
    QVERIFY(warning->isVisible());
    source->submit(frame, GPSTest::nowMs());
    QCOMPARE(corrections->vehicleBytesSubmitted(), submitted);
    links->setPrimaryLinkByName(QStringLiteral("Regular"));
    QVERIFY(!warning->isVisible());
    source->submit(frame, GPSTest::nowMs());
    QCOMPARE(corrections->vehicleBytesSubmitted(), submitted + quint64(frame.size()));
}

void RTCMMAVLinkVehicleTest::_replayExcludedFromLiveAdmissions()
{
    QByteArray tlog;
    const auto append = [&tlog](quint64 timeUs, const mavlink_message_t& message) {
        const quint64 timestamp = qToBigEndian(timeUs);
        tlog.append(reinterpret_cast<const char*>(&timestamp), sizeof(timestamp));
        uint8_t buffer[MAVLINK_MAX_PACKET_LEN]{};
        const int size = mavlink_msg_to_send_buffer(buffer, &message);
        tlog.append(reinterpret_cast<const char*>(buffer), size);
    };
    for (int index = 0; index < 3; ++index) {
        const quint64 timestamp = 1700000000000000ULL + index * 1000000ULL;
        mavlink_message_t heartbeat{};
        mavlink_msg_heartbeat_pack(1, MAV_COMP_ID_AUTOPILOT1, &heartbeat, MAV_TYPE_GENERIC, MAV_AUTOPILOT_PX4, 0, 0, MAV_STATE_ACTIVE);
        append(timestamp, heartbeat);
        mavlink_message_t position{};
        mavlink_msg_global_position_int_pack(1, MAV_COMP_ID_AUTOPILOT1, &position, 0, 473977000, 85456000, 450000, 0, 0, 0, 0, 0);
        append(timestamp + 100000, position);
    }
    const auto cleanup = qScopeGuard([this]() {
        disconnectAllLinks();
        MAVLinkProtocol::instance()->suspendLogForReplay(false);
        linkManager()->setConnectionsAllowed();
    });

    auto replayConfig = std::make_shared<LogReplayConfiguration>(QStringLiteral("Correction replay"));
    replayConfig->setDynamic(true);
    replayConfig->setLogFilename(writeTempFile(QStringLiteral("correction-replay.tlog"), tlog));
    SharedLinkConfigurationPtr sharedConfig = replayConfig;
    QVERIFY(linkManager()->createConnectedLink(sharedConfig));
    const auto replay = linkManager()->sharedLinkInterfacePointerForLink(replayConfig->link());
    QVERIFY(replay);
    auto* replayLink = qobject_cast<LogReplayLink*>(replay.get());
    QVERIFY(replayLink);
    auto* replayVehicle = waitForVehicleConnect();
    QVERIFY(replayVehicle);
    QVERIFY(replay->isConnected());
    QVERIFY(replay->isLogReplay());
    QCOMPARE(replayVehicle->vehicleLinkManager()->primaryLink().lock(), replay);
    QTRY_VERIFY_WITH_TIMEOUT(replayVehicle->coordinate().isValid(), TestTimeout::mediumMs());
    replayLink->pause();
    QTRY_VERIFY_WITH_TIMEOUT(!replayLink->isPlaying(), TestTimeout::mediumMs());

    {
        GPSTest::BaseStationMapFixture map;
        QVERIFY2(map.open(), qPrintable(map.engine.lastError()));
        QCOMPARE(MultiVehicleManager::instance()->activeVehicle(), replayVehicle);
        QVERIFY(!replayVehicle->vehicleLinkManager()->communicationLost());
        replayVehicle->gpsFactGroup()->handleMessage(replayVehicle, GPSTest::gpsRtkMessage());
        QVERIFY(map.pin->isVisible() && map.path->coordinates().isEmpty());
        QVERIFY(!map.line->isVisible() && !map.label->isVisible());
    }

    GPSTest::ScriptedNTRIP ntrip;
    NTRIPVehicleGgaSource source(&ntrip.scheduler);
    source.attach(&ntrip.manager);
    GPSTest::NTRIPAttempts attempts(ntrip.manager, true);
    GPSTest::initialize(ntrip.manager, GPSTest::vehicleGateConfiguration());
    QCOMPARE(ntrip.manager.connectionStatus(), NTRIPManager::ConnectionStatus::Reconnecting);
    QVERIFY(attempts.hosts.isEmpty());

    RTCMMAVLink sender;
    VehicleRTCMOutputs::bind(&sender);
    const QByteArray payload(360, 'R');
    QVERIFY(sender.outputs().isEmpty());
    sender.submitToOutputs(payload, 0ms);
    QCOMPARE(sender.totalBytesSubmitted(), 0ULL);

    const auto [liveVehicle, live] = createAdditionalMockVehicle(QStringLiteral("Live corrections"));
    QVERIFY(liveVehicle && liveVehicle != replayVehicle && live);
    auto* vehicles = MultiVehicleManager::instance();
    QCOMPARE(vehicles->vehicles()->count(), 2);
    QVERIFY(replay->isConnected());
    QCOMPARE(liveVehicle->vehicleLinkManager()->primaryLink().lock().get(), live);
    QCOMPARE(ntrip.manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connected);
    QCOMPARE(attempts.hosts.size(), 1);
    const auto destinations = sender.outputs();
    QCOMPARE(destinations.size(), 1);
    sender.submitToOutputs(payload, 0ms);
    QCOMPARE(sender.totalBytesSubmitted(), quint64(payload.size()));

    replay->disconnect();
    QTRY_COMPARE_WITH_TIMEOUT(vehicles->vehicles()->count(), 1, TestTimeout::mediumMs());
    QCOMPARE(sender.outputs().size(), 1);
    sender.submitToOutputs(payload, 0ms);
    QCOMPARE(sender.totalBytesSubmitted(), quint64(2 * payload.size()));
}

void RTCMMAVLinkVehicleTest::_settingSelectsVehicles()
{
    // The first vehicle to connect is the active one.
    auto* first = createMockLinkAndWaitForVehicle(QStringLiteral("First"));
    QVERIFY(first);
    QTRY_VERIFY_WITH_TIMEOUT(first->isInitialConnectComplete(), TestTimeout::mediumMs());
    auto* firstLink = qobject_cast<MockLink*>(first->vehicleLinkManager()->primaryLink().lock().get());
    QVERIFY(firstLink);
    const auto [second, secondLink] = createAdditionalMockVehicle(QStringLiteral("Second"));
    QVERIFY(second && second != first && secondLink);
    auto* vehicles = MultiVehicleManager::instance();
    QCOMPARE(vehicles->activeVehicle(), first);

    auto* settings = SettingsManager::instance()->gpsCorrectionSettings();
    settings->rtcmUdpInputEnabled()->setRawValue(false);
    settings->rtcmUdpOutputEnabled()->setRawValue(false);
    settings->correctionSource()->setRawValue(GPSCorrectionSettings::HighestPriority);
    settings->correctionVehicles()->setRawValue(GPSCorrectionSettings::AllVehicles);
    GPSCorrectionManager corrections;
    GPSVehicleBindings::bindCorrections(&corrections);
    GPSSettingsBindings::bindCorrections(settings, &corrections);
    const auto source = corrections.openSource(GPSCorrectionSettings::Ntrip, {});

    // One frame is one GPS_RTCM_DATA message. The bytes admitted give the number of links it went to, and the
    // messages each vehicle received tell which.
    const auto frame = GPSTest::rtcmMessage(1077);
    int toFirst = 0;
    int toSecond = 0;
    const auto frameReaches = [&](bool reachesFirst, bool reachesSecond) {
        source->submit(frame, GPSTest::nowMs());
        toFirst += reachesFirst;
        toSecond += reachesSecond;
        const auto frames = static_cast<quint64>(toFirst + toSecond);
        return corrections.completeFrames() == frames && corrections.incompleteFrames() == 0 && corrections.vehicleBytesSubmitted() == frames * frame.size() &&
            QTest::qWaitFor(
                   [&]() {
                       return firstLink->receivedMavlinkMessageCount(MAVLINK_MSG_ID_GPS_RTCM_DATA) == toFirst &&
                           secondLink->receivedMavlinkMessageCount(MAVLINK_MSG_ID_GPS_RTCM_DATA) == toSecond;
                   },
                   TestTimeout::mediumMs());
    };
    QVERIFY(frameReaches(true, true));

    settings->correctionVehicles()->setRawValue(GPSCorrectionSettings::ActiveVehicle);
    QVERIFY(frameReaches(true, false));

    GPSTest::QmlEngine engine;
    auto panel =
        engine.create(GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Corrections/CorrectionsStatus.qml")), {{QStringLiteral("corrections"), QVariant::fromValue(&corrections)}});
    QVERIFY2(panel, qPrintable(engine.lastError()));
    auto* shared = panel->findChild<QQuickItem*>(QStringLiteral("correctionsSharedLinkWarning"));
    auto* unavailable = panel->findChild<QQuickItem*>(QStringLiteral("correctionsNoVehicleOutput"));
    QVERIFY(unavailable && !unavailable->isVisible());
    QVERIFY(shared && !shared->isVisible());

    // The active link is also a backup for another vehicle. Sending once reaches the whole link.
    second->vehicleLinkManager()->mavlinkMessageReceived(firstLink, mavlink_message_t{});
    QVERIFY(second->vehicleLinkManager()->containsLink(firstLink));
    QCOMPARE(second->vehicleLinkManager()->primaryLink().lock().get(), secondLink);
    QVERIFY(frameReaches(true, false));
    QTRY_VERIFY_WITH_TIMEOUT(shared->isVisible(), TestTimeout::mediumMs());

    // The corrections follow the active vehicle.
    vehicles->setActiveVehicle(second);
    QTRY_COMPARE_WITH_TIMEOUT(vehicles->activeVehicle(), second, TestTimeout::mediumMs());
    QVERIFY(frameReaches(false, true));
    QTRY_VERIFY_WITH_TIMEOUT(!shared->isVisible(), TestTimeout::mediumMs());

    // Connected vehicles receive nothing while none of them is active.
    vehicles->setActiveVehicle(nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(!vehicles->activeVehicle(), TestTimeout::mediumMs());
    QVERIFY(frameReaches(false, false));
    QVERIFY(corrections.rtcmMavlink()->outputs().isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(unavailable->isVisible(), TestTimeout::mediumMs());

    settings->correctionVehicles()->setRawValue(GPSCorrectionSettings::AllVehicles);
    QVERIFY(frameReaches(true, true));

    QTRY_VERIFY_WITH_TIMEOUT(!unavailable->isVisible(), TestTimeout::mediumMs());
    using Fix = RTCMMAVLink::VehicleFix;
    const int firstId = static_cast<int>(first->id());
    const int secondId = static_cast<int>(second->id());
    second->gpsFactGroup()->handleMessage(second, GPSTest::gpsRawMessage({.fixType = GPS_FIX_TYPE_RTK_FLOAT}));
    const auto routes = corrections.rtcmMavlink()->outputs();
    QCOMPARE(routes.size(), 2);
    const auto verifyRecipients = [firstId, secondId](const QList<Fix>& recipients) {
        QCOMPARE(recipients.size(), 2);
        QVERIFY(recipients.contains({.id = firstId, .rtkFix = false}));
        QVERIFY(recipients.contains({.id = secondId, .rtkFix = true}));
    };
    QCOMPARE(routes.first().vehicles.size(), 1);
    verifyRecipients(routes.first().vehicles + routes.last().vehicles);
    vehicles->setActiveVehicle(first);
    QTRY_COMPARE_WITH_TIMEOUT(vehicles->activeVehicle(), first, TestTimeout::mediumMs());

    second->vehicleLinkManager()->setPrimaryLinkByName(firstLink->linkConfiguration()->name());
    QCOMPARE(second->vehicleLinkManager()->primaryLink().lock().get(), firstLink);
    second->gpsFactGroup()->handleMessage(second, GPSTest::gpsRawMessage({.fixType = GPS_FIX_TYPE_RTK_FLOAT}));
    const auto sharedRoutes = corrections.rtcmMavlink()->outputs();
    QCOMPARE(sharedRoutes.size(), 1);
    verifyRecipients(sharedRoutes.first().vehicles);
    QVERIFY(frameReaches(true, false));
    QVERIFY(!shared->isVisible());
}

/// From a correction source to the fix the vehicle reports back.
void RTCMMAVLinkVehicleTest::_simulatedVehicleReachesRtk()
{
    const auto disconnectFirst = qScopeGuard([this] { disconnectAllLinks(); });
    auto* vehicle = createMockLinkAndWaitForVehicle();
    QVERIFY(vehicle);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle->isInitialConnectComplete(), TestTimeout::mediumMs());
    const auto* fix = vehicle->gpsFactGroup()->lock();
    QTRY_COMPARE_WITH_TIMEOUT(fix->rawValue().toInt(), GPS_FIX_TYPE_3D_FIX, TestTimeout::mediumMs());

    GPSCorrectionManager corrections;
    GPSVehicleBindings::bindCorrections(&corrections);
    const auto source = corrections.openSource(GPSCorrectionSettings::Ntrip, {});
    QTimer base;
    uint32_t epoch = 0;
    (void) connect(&base, &QTimer::timeout, &base, [&] {
        source->submit(GPSTest::rtcmStation1005(), GPSTest::nowMs());
        source->submit(GPSTest::rtcmMsmFrame(1077, 12, ++epoch), GPSTest::nowMs());
    });
    base.start(100ms);
    QTRY_COMPARE_WITH_TIMEOUT(fix->rawValue().toInt(), GPS_FIX_TYPE_RTK_FLOAT, TestTimeout::mediumMs());
    QTRY_COMPARE_WITH_TIMEOUT(fix->rawValue().toInt(), GPS_FIX_TYPE_RTK_FIXED, TestTimeout::mediumMs());
}

void RTCMMAVLinkVehicleTest::_radioReportsBuffer()
{
    const auto disconnectFirst = qScopeGuard([this] { disconnectAllLinks(); });
    auto* vehicle = createMockLinkAndWaitForVehicle();
    QVERIFY(vehicle);
    const auto link = vehicle->vehicleLinkManager()->primaryLink().lock();
    QVERIFY(link);
    RTCMMAVLink sender;
    VehicleRTCMOutputs::bind(&sender);
    const auto reported = [&] { return sender.outputs().value(0).load.radioFreeBuffer; };
    link->reportRadioStatus(10);
    QCOMPARE(reported(), std::optional(10));
    link->reportRadioStatus(0);
    QCOMPARE(reported(), std::optional(0));
    QCOMPARE(link->radioFreeTransmitBuffer(0ms), std::nullopt);

    // A bridge that never fills in the field does not look like a full radio.
    auto config = std::make_shared<MockConfiguration>(QStringLiteral("Bridge"));
    config->setDynamic(true);
    config->setSendRadioStatus(false);
    SharedLinkConfigurationPtr sharedConfig = config;
    QVERIFY(linkManager()->createConnectedLink(sharedConfig));
    config->link()->reportRadioStatus(0);
    QCOMPARE(config->link()->radioFreeTransmitBuffer(), std::nullopt);
}

void RTCMMAVLinkVehicleTest::_slowSerialLink_data()
{
    QTest::addColumn<int>("epochsPerSecond");
    QTest::addColumn<bool>("overloaded");
    QTest::newRow("1 Hz") << 1 << false;
    QTest::newRow("10 Hz") << 10 << true;
}

/// Corrections must neither arrive stale nor hold up commands, even when the link cannot carry all of them.
void RTCMMAVLinkVehicleTest::_slowSerialLink()
{
#ifdef QGC_TEST_SLOW_SERIAL_LINK
    constexpr auto STREAM_DURATION = 10s;
    constexpr auto MAX_COMMAND_DELAY = 1s;
    constexpr auto MAX_CORRECTION_AGE = GPSCorrectionSelector::FRESHNESS_TIMEOUT;

    QFETCH(int, epochsPerSecond);
    QFETCH(bool, overloaded);

    ManualScheduler scheduler;
    SlowRadio radio(scheduler);
    QVERIFY(radio.terminal.isValid());
    const auto disconnectFirst = qScopeGuard([this] { disconnectAllLinks(); });

    // The mock link completes the vehicle's initial connect, then the radio becomes its primary link.
    auto* vehicle = createMockLinkAndWaitForVehicle();
    QVERIFY(vehicle);
    QTRY_VERIFY_WITH_TIMEOUT(vehicle->isInitialConnectComplete(), TestTimeout::mediumMs());
    auto config = std::make_shared<SerialConfiguration>(QStringLiteral("Radio"));
    config->setDynamic(true);
    config->setPortName(radio.terminal.slavePath());
    config->setBaud(SlowRadio::BAUD);
    SharedLinkConfigurationPtr sharedConfig = config;
    QVERIFY(linkManager()->createConnectedLink(sharedConfig));
    auto* link = qobject_cast<SerialLink*>(config->link());
    QVERIFY(link);
    radio.attach(link);
    QTRY_VERIFY_WITH_TIMEOUT(link->isConnected(), TestTimeout::mediumMs());
    auto* links = vehicle->vehicleLinkManager();
    links->setCommunicationLostEnabled(false);
    links->mavlinkMessageReceived(link, mavlink_message_t{});
    links->setPrimaryLinkByName(config->name());
    QCOMPARE(links->primaryLink().lock().get(), link);

    qint64 oldestCorrectionMs = 0;
    std::optional<qint64> commandSentMs;
    std::optional<qint64> commandDelayMs;
    QList<qint64> epochSentMs;
    const auto received = [&](const mavlink_message_t& message) {
        const qint64 now = scheduler.nowMs();
        if (const auto epoch = gpsEpoch(message)) {
            oldestCorrectionMs = (std::max) (oldestCorrectionMs, now - epochSentMs.at(*epoch));
        } else if (message.msgid == MAVLINK_MSG_ID_COMMAND_LONG && commandSentMs && !commandDelayMs &&
                   mavlink_msg_command_long_get_command(&message) == MAV_CMD_NAV_RETURN_TO_LAUNCH) {
            commandDelayMs = now - *commandSentMs;
        }
    };

    GPSCorrectionManager corrections(nullptr, &scheduler);
    GPSVehicleBindings::bindCorrections(&corrections);
    const auto source = corrections.openSource(GPSCorrectionSettings::Ntrip, {});
    const int stepsPerEpoch = static_cast<int>(1s / SlowRadio::STEP) / epochsPerSecond;
    for (int step = 0; step < STREAM_DURATION / SlowRadio::STEP; ++step) {
        if (step % stepsPerEpoch == 0) {
            const auto frames = baseEpoch(static_cast<quint8>(epochSentMs.size()));
            epochSentMs.append(scheduler.nowMs());
            for (const auto& frame : frames) {
                source->submit(frame, scheduler.nowMs());
            }
        }
        QVERIFY(radio.step(received));
    }
    QCOMPARE(corrections.linkCapacityWarning().contains(QStringLiteral("link Radio at 57600 baud")), overloaded);
    commandSentMs = scheduler.nowMs();
    vehicle->sendMavCommand(MAV_COMP_ID_AUTOPILOT1, MAV_CMD_NAV_RETURN_TO_LAUNCH, false);
    for (int step = 0; step < 60s / SlowRadio::STEP && !commandDelayMs; ++step) {
        QVERIFY(radio.step(received));
    }
    QVERIFY(commandDelayMs);
    QVERIFY(oldestCorrectionMs > 0);

    const QByteArray command = QStringLiteral("the command arrived after %1 ms").arg(*commandDelayMs).toUtf8();
    const QByteArray correction = QStringLiteral("the oldest correction arrived after %1 ms").arg(oldestCorrectionMs).toUtf8();
    QVERIFY2(*commandDelayMs <= std::chrono::milliseconds(MAX_COMMAND_DELAY).count(), command.constData());
    QVERIFY2(oldestCorrectionMs <= std::chrono::milliseconds(MAX_CORRECTION_AGE).count(), correction.constData());
#else
    QSKIP("Pseudo-terminals stand in for the radio only on Linux with serial support");
#endif
}

UT_REGISTER_TEST(RTCMMAVLinkVehicleTest)
