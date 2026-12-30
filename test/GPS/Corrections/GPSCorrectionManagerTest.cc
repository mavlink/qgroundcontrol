#include "GPSCorrectionManagerTest.h"

#include <QtCore/QRegularExpression>
#include <QtNetwork/QNetworkDatagram>
#include <QtNetwork/QNetworkInterface>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtNetwork/QUdpSocket>
#include <QtTest/QSignalSpy>

#include "Corrections/Support/CorrectionFixture.h"
#include "GPSCorrectionManager.h"
#include "GPSCorrectionSettings.h"
#include "GPSReceiver.h"
#include "GPSSettingsBindings.h"
#include "ManualScheduler.h"
#include "NTRIP/Support/MockNTRIPTransport.h"
#include "NTRIPManager.h"
#include "NTRIPSettings.h"
#include "Protocols/Support/ProtocolTestPackets.h"
#include "RTCM/Support/RTCMTestFrames.h"
#include "RTCMUdpInput.h"
#include "SettingsManager.h"
#include "Support/GPSTestHelpers.h"
#include "Transport/Support/UnusedUdpPort.h"

using namespace GPSTest;

namespace {

void configureUdp(GPSCorrectionSettings* settings, quint16 port)
{
    SettingsManager::instance()->ntripSettings()->ntripServerConnectEnabled()->setRawValue(false);
    settings->rtcmUdpInputEnabled()->setRawValue(true);
    settings->rtcmUdpInputPort()->setRawValue(port);
    settings->correctionSource()->setRawValue(GPSCorrectionSettings::HighestPriority);
}

void configureUdpOutput(GPSCorrectionSettings* settings, const QString& address, quint16 port)
{
    settings->rtcmUdpOutputAddress()->setRawValue(address);
    settings->rtcmUdpOutputPort()->setRawValue(port);
    settings->rtcmUdpOutputEnabled()->setRawValue(true);
}

const UdpForwarder* udpForwarding(const GPSCorrectionManager& corrections)
{
    return corrections.findChild<UdpForwarder*>();
}

/// The port the UDP input listens on, or 0 while it holds no bound socket.
quint16 udpInputPort(const GPSCorrectionManager& corrections)
{
    const auto* input = corrections.findChild<RTCMUdpInput*>();
    if (!input) {
        return 0;
    }
    for (const auto* socket : input->findChildren<QUdpSocket*>()) {
        if (socket->state() == QAbstractSocket::BoundState) {
            return socket->localPort();
        }
    }
    return 0;
}

/// Offers @a data, received now, from @a source.
void submitNow(const std::unique_ptr<GPSCorrectionSourceHandle>& source, const QByteArray& data)
{
    source->submit(data, GPSTest::nowMs());
}

}  // namespace

quint16 GPSCorrectionManagerTest::_listenOnUnusedPort(GPSCorrectionSettings* settings, const GPSCorrectionManager& corrections)
{
    int failures = 0;
    const quint16 port = bindUnusedUdpPort(
        [&](quint16 candidate) {
            settings->rtcmUdpInputPort()->setRawValue(candidate);
            return udpInputPort(corrections) == candidate;
        },
        failures);
    if (failures > 0) {
        // Another process took a probed port before the input bound it; the next port was tried.
        ignoreLogMessage("GPS.Corrections.GPSCorrectionManager", QtWarningMsg, QRegularExpression(QStringLiteral("^UDP correction input unavailable")));
    }
    return port;
}

void GPSCorrectionManagerTest::_partialDeliveryAndRecovery()
{
    CorrectionFixture fixture;
    fixture.links = {{.vehicles = {{7, true}}}, {.vehicles = {{2, true}}}};
    const auto frame = rtcmMsmFrame(1077, 9);
    fixture.submit(frame);
    fixture.links[1].rejectAt = 1;
    fixture.submit(frame);
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE));
    QCOMPARE(fixture.shown, QStringList{QStringLiteral("RTK correction stream stopped for vehicles 2, 7.")});
    QCOMPARE(fixture.spoken, fixture.shown);

    // The stream is back on one link. Wait for the other affected link before announcing recovery.
    fixture.submit(frame);
    QVERIFY(advanceTick(fixture.scheduler));
    QCOMPARE(fixture.spoken, fixture.shown);
    fixture.links[0].rejectAt = 1;
    fixture.links[1].rejectAt = 0;
    fixture.submit(frame);
    QVERIFY(advanceTick(fixture.scheduler));
    QCOMPARE(fixture.spoken.size(), 2);
    QCOMPARE(fixture.spoken.last(), QStringLiteral("RTK correction stream resumed."));
}

void GPSCorrectionManagerTest::_secondLossAfterPartialRecovery()
{
    CorrectionFixture fixture;
    fixture.links = {{.vehicles = {{1, true}}}, {.vehicles = {{2, true}}}};
    const auto frame = rtcmMsmFrame(1077, 9);
    fixture.submit(frame);
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE));
    QCOMPARE(fixture.shown.size(), 1);

    // Only vehicle 1 recovers before the next interruption.
    fixture.links[1].rejectAt = 1;
    fixture.submit(frame);
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE));
    QCOMPARE(fixture.shown, QStringList({QStringLiteral("RTK correction stream stopped for vehicles 1, 2."), QStringLiteral("RTK correction stream stopped for vehicle 1.")}));
    QCOMPARE(fixture.spoken, fixture.shown);

    // The first interruption is still outstanding on vehicle 2.
    fixture.submit(frame);
    QVERIFY(advanceTick(fixture.scheduler));
    QCOMPARE(fixture.spoken, fixture.shown);
    fixture.links[1].rejectAt = 0;
    fixture.submit(frame);
    QVERIFY(advanceTick(fixture.scheduler));
    QCOMPARE(fixture.spoken.size(), 3);
    QCOMPARE(fixture.spoken.last(), QStringLiteral("RTK correction stream resumed."));
}

void GPSCorrectionManagerTest::_disconnectDuringPartialRecovery()
{
    CorrectionFixture fixture;
    fixture.links = {{.vehicles = {{1, true}}}, {.vehicles = {{2, true}}}};
    const auto frame = rtcmMsmFrame(1077, 9);
    fixture.submit(frame);
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE));
    fixture.links[1].rejectAt = 1;
    fixture.submit(frame);
    QVERIFY(advanceTick(fixture.scheduler));
    QCOMPARE(fixture.spoken, fixture.shown);

    fixture.links.removeLast();
    fixture.submit(frame);
    QVERIFY(advanceTick(fixture.scheduler));
    QCOMPARE(fixture.spoken.size(), 2);
    QCOMPARE(fixture.spoken.last(), QStringLiteral("RTK correction stream resumed."));
    fixture.submit(frame);
    QVERIFY(advanceTick(fixture.scheduler));
    QCOMPARE(fixture.spoken.size(), 2);
}

void GPSCorrectionManagerTest::_freshInputRestartsHoldOff()
{
    using namespace std::chrono_literals;
    CorrectionFixture fixture;
    fixture.links.first().vehicles = {{1, true}};
    const auto frame = rtcmMsmFrame(1077, 9);
    fixture.submit(frame);
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE - 1s));
    fixture.links.first().rejectAt = 1;
    fixture.submit(frame);
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE - 1s));
    QVERIFY(fixture.shown.isEmpty());
    QVERIFY(advanceTick(fixture.scheduler));
    QCOMPARE(fixture.shown.size(), 1);
}

void GPSCorrectionManagerTest::_closingSourceDisarmsAlerts()
{
    CorrectionFixture fixture;
    fixture.links.first().vehicles = {{1, true}};
    fixture.submit(rtcmMsmFrame(1077, 9));
    QVERIFY(advanceTick(fixture.scheduler));
    fixture.source.reset();
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE));
    QCOMPARE(fixture.corrections.state(), GPSCorrectionManager::State::Inactive);
    QVERIFY(fixture.shown.isEmpty());
    QVERIFY(fixture.spoken.isEmpty());
}

void GPSCorrectionManagerTest::_lossFollowsQueuedFrames()
{
    CorrectionFixture fixture;
    const auto frame = rtcmMessage(1077, 352);
    QCOMPARE(frame.size(), 360);
    // The newly active vehicle reported RTK independently and never received this frame.
    fixture.links.first().vehicles = {{1, true}};
    fixture.submit(frame);
    fixture.links.first().vehicles = {{2, true}};
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE));
    QVERIFY(fixture.shown.isEmpty() && fixture.spoken.isEmpty());

    // Both links accept the payload. Only vehicle 2's link accepts the required empty terminator.
    fixture.links.append({.vehicles = {{3, true}}, .rejectAt = 3});
    fixture.submit(frame);
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE));
    QCOMPARE(fixture.corrections.completeFrames(), 2ULL);
    QCOMPARE(fixture.corrections.incompleteFrames(), 1ULL);
    QCOMPARE(fixture.corrections.vehicleBytesSubmitted(), 1080ULL);
    QCOMPARE(fixture.shown, QStringList{QStringLiteral("RTK correction stream stopped for vehicle 2.")});
    QCOMPARE(fixture.spoken, fixture.shown);

    fixture.links.first().rejectAt = 1;
    fixture.submit(frame);
    QVERIFY(advanceTick(fixture.scheduler));
    QCOMPARE(fixture.corrections.incompleteFrames(), 3ULL);
    QCOMPARE(fixture.spoken, fixture.shown);
    fixture.links.first().rejectAt = 0;
    fixture.submit(frame);
    QVERIFY(advanceTick(fixture.scheduler));
    QCOMPARE(fixture.spoken.size(), 2);
    QCOMPARE(fixture.spoken.last(), QStringLiteral("RTK correction stream resumed."));
}

void GPSCorrectionManagerTest::_noVehicleOutputFollowsSelection()
{
    CorrectionFixture fixture(GPSCorrectionSettings::Udp);
    auto& corrections = fixture.corrections;
    auto& scheduler = fixture.scheduler;
    QSignalSpy changed(&corrections, &GPSCorrectionManager::noVehicleOutputChanged);
    fixture.links.clear();
    QVERIFY(advanceTick(scheduler));
    QVERIFY(!corrections.noVehicleOutput());
    fixture.submit(rtcmMsmFrame(1077, 9));
    QVERIFY(advanceDiagnostics(scheduler));
    QVERIFY(corrections.noVehicleOutput());
    QCOMPARE(corrections.incompleteFrames(), 0ULL);
    QVERIFY(advanceTick(scheduler));
    QCOMPARE(changed.size(), 1);
    fixture.links.append(ScriptedCorrectionLink{});
    QVERIFY(advanceTick(scheduler));
    QVERIFY(!corrections.noVehicleOutput());
    fixture.links.clear();
    QVERIFY(advanceTick(scheduler));
    QVERIFY(corrections.noVehicleOutput());
    QVERIFY(scheduler.advanceBy(GPSCorrectionSelector::FRESHNESS_TIMEOUT));
    QVERIFY(!corrections.noVehicleOutput());
    QCOMPARE(changed.size(), 4);
}

void GPSCorrectionManagerTest::_activeLinkStatusAndShutdown()
{
    using ActiveLink = GPSCorrectionManager::ActiveLink;
    GPSCorrectionManager corrections;
    QSignalSpy changed(&corrections, &GPSCorrectionManager::activeLinkChanged);
    corrections.setActiveLink(ActiveLink::Eligible);
    corrections.setActiveLink(ActiveLink::Eligible);
    QCOMPARE(changed.size(), 1);
    QVERIFY(corrections.activeLinkEligible() && !corrections.activeLinkHighLatency());

    corrections.setActiveLink(ActiveLink::HighLatency);
    QCOMPARE(changed.size(), 2);
    QVERIFY(!corrections.activeLinkEligible() && corrections.activeLinkHighLatency());

    corrections.shutdown();
    corrections.setActiveLink(ActiveLink::Eligible);
    QCOMPARE(changed.size(), 3);
    QVERIFY(!corrections.activeLinkEligible() && !corrections.activeLinkHighLatency());
}

void GPSCorrectionManagerTest::_warnsWhenLinkIsTooSlow()
{
    using namespace std::chrono_literals;
    CorrectionFixture fixture;
    auto& corrections = fixture.corrections;
    // Each second takes two full fragments and a terminator, each with 14 bytes of MAVLink framing: 402 bytes, or 4020
    // baud, which is all that corrections may take of this rate.
    const auto frame = rtcmMessage(1077, 352);
    constexpr qint32 NEEDED_BAUD = 5025;
    const auto stream = [&](std::chrono::seconds duration) { return fixture.streamFor(duration, {}, {frame}); };
    fixture.links = {{.name = QStringLiteral("Fast"), .load = {.baud = NEEDED_BAUD}}, {.name = QStringLiteral("Network")}};
    QSignalSpy changed(&corrections, &GPSCorrectionManager::linkCapacityWarningChanged);

    QVERIFY(stream(21s));
    QCOMPARE(corrections.linkCapacityWarning(), QString());
    fixture.links.append({.name = QStringLiteral("Slow"), .load = {.baud = 2500}});
    fixture.links.append({.name = QStringLiteral("Slower than needed"), .load = {.baud = NEEDED_BAUD - 1}});
    QVERIFY(stream(1s));
    QVERIFY2(corrections.linkCapacityWarning().contains(QStringLiteral("201% of the capacity they have on link Slow at 2500 baud")), qPrintable(corrections.linkCapacityWarning()));
    fixture.links.remove(2);
    QVERIFY(stream(1s));
    QVERIFY2(
        corrections.linkCapacityWarning().contains(QStringLiteral("101% of the capacity they have on link Slower than needed")), qPrintable(corrections.linkCapacityWarning()));
    fixture.links.removeLast();
    QVERIFY(stream(1s));
    QCOMPARE(corrections.linkCapacityWarning(), QString());

    // A stale stream needs nothing, and a resumed one is judged only after a full window.
    fixture.links.first().load.baud = NEEDED_BAUD - 1;
    QVERIFY(stream(1s));
    QVERIFY(!corrections.linkCapacityWarning().isEmpty());
    QVERIFY(fixture.scheduler.advanceBy(GPSCorrectionSelector::FRESHNESS_TIMEOUT));
    QCOMPARE(corrections.linkCapacityWarning(), QString());
    QVERIFY(stream(9s));
    QCOMPARE(corrections.linkCapacityWarning(), QString());
    QVERIFY(stream(2s));
    QVERIFY(!corrections.linkCapacityWarning().isEmpty());
    QCOMPARE(changed.size(), 6);

    // A link without a baud rate is named once it keeps reporting a backlog.
    fixture.links = {{.name = QStringLiteral("Idle")}, {.name = QStringLiteral("Network"), .load = {.bytesToWrite = 4000}}};
    QVERIFY(fixture.streamFor(1s, {{1077, 9}}));
    QCOMPARE(corrections.linkCapacityWarning(), QString());
    QVERIFY(fixture.streamFor(2s, {{1077, 9}}));
    QVERIFY2(corrections.linkCapacityWarning().startsWith(QStringLiteral("Link Network cannot keep up")), qPrintable(corrections.linkCapacityWarning()));
}

void GPSCorrectionManagerTest::_tellsUserWhenVehiclesLoseCorrections()
{
    using namespace std::chrono_literals;
    CorrectionFixture fixture;
    auto& vehicles = fixture.links.first().vehicles;
    vehicles = {{.id = 3, .rtkFix = true}, {.id = 4, .rtkFix = false}};
    const auto streamFor = [&](std::chrono::seconds duration) { return fixture.streamFor(duration, {{1077, 9}}); };

    QVERIFY(streamFor(3s));
    QCOMPARE(fixture.corrections.state(), GPSCorrectionManager::State::Fresh);

    // Diagnostics and loss monitoring use the same destination snapshot on each tick.
    const int beforeTick = fixture.selections;
    QVERIFY(advanceTick(fixture.scheduler));
    QCOMPARE(fixture.selections, beforeTick + 1);

    // A fix can degrade before QGC declares the stream stale.
    vehicles[0].rtkFix = false;
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE - 3s));
    QCOMPARE(fixture.corrections.state(), GPSCorrectionManager::State::Waiting);
    QCOMPARE(fixture.shown, QStringList());
    QCOMPARE(fixture.spoken, QStringList());
    QVERIFY(advanceTick(fixture.scheduler));
    const QString lost = QStringLiteral("RTK correction stream stopped for vehicle 3.");
    QCOMPARE(fixture.shown, QStringList{lost});
    QCOMPARE(fixture.spoken, QStringList{lost});
    QVERIFY(fixture.scheduler.advanceBy(60s));
    QCOMPARE(fixture.shown.size(), 1);
    QCOMPARE(fixture.spoken.size(), 1);

    QVERIFY(streamFor(2s));
    QCOMPARE(fixture.spoken, QStringList({lost, QStringLiteral("RTK correction stream resumed.")}));
    QCOMPARE(fixture.shown.size(), 1);

    vehicles = {{.id = 4, .rtkFix = true}, {.id = 3, .rtkFix = true}};
    QVERIFY(streamFor(2s));
    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE - 2s));
    QCOMPARE(fixture.corrections.state(), GPSCorrectionManager::State::Waiting);
    QVERIFY(streamFor(2s));
    QCOMPARE(fixture.shown.size(), 1);
    QCOMPARE(fixture.spoken.size(), 2);

    QVERIFY(fixture.scheduler.advanceBy(CorrectionFixture::OUTAGE));
    const QString bothLost = QStringLiteral("RTK correction stream stopped for vehicles 3, 4.");
    QCOMPARE(fixture.shown, QStringList({lost, bothLost}));
    QCOMPARE(fixture.spoken.size(), 3);
    QCOMPARE(fixture.spoken.constLast(), bothLost);

    fixture.corrections.shutdown();
    const int selections = fixture.selections;
    fixture.submit(rtcmMsmFrame(1077, 9));
    QVERIFY(fixture.scheduler.advanceBy(60s));
    QCOMPARE(fixture.selections, selections);
    QCOMPARE(fixture.spoken.size(), 3);
}

void GPSCorrectionManagerTest::_sourcesShareForwarder()
{
    auto* settings = SettingsManager::instance()->gpsCorrectionSettings();
    configureUdp(settings, 0);
    auto* ntripSettings = SettingsManager::instance()->ntripSettings();
    ntripSettings->ntripServerHostAddress()->setRawValue(QStringLiteral("caster.example.com"));
    ntripSettings->ntripMountpoint()->setRawValue(QStringLiteral("TEST"));
    settings->rtcmUdpOutputEnabled()->setRawValue(false);
    GPSCorrectionManager corrections;
    NTRIPManager ntrip(nullptr, nullptr, {.corrections = &corrections});
    GPSSettingsBindings::bindNtrip(ntripSettings, &ntrip);
    auto* stream = injectMockTransport(ntrip);
    ntrip.init();
    settings->correctionSource()->setRawValue(GPSCorrectionSettings::LocalReceiver);
    GPSSettingsBindings::bindCorrections(settings, &corrections);
    // Port 0 listens on a port the system chooses.
    const quint16 port = udpInputPort(corrections);
    QVERIFY(port);
    auto local = corrections.openSource(GPSCorrectionSettings::LocalReceiver, {});
    QSignalSpy submitted(&corrections, &GPSCorrectionManager::vehicleBytesSubmittedChanged);
    QList<uint8_t> sequences;
    corrections.rtcmMavlink()->setOutputProvider([&]() {
        return QList<RTCMMAVLink::Output>{{.send = [&](const GPSRTCMPacket& packet) {
            if (((packet.flags >> 1) & 0x03U) == 0) {
                sequences.append(packet.flags >> 3);
            }
            return true;
        }}};
    });
    const QByteArray frame = GPSTest::rtcmMessage(1077, 500);
    quint64 expected = 0;
    submitNow(local, frame);
    expected += frame.size();
    QCOMPARE(corrections.vehicleBytesSubmitted(), expected);
    settings->correctionSource()->setRawValue(GPSCorrectionSettings::Udp);
    QUdpSocket sender;
    QCOMPARE(sender.writeDatagram(frame, QHostAddress::LocalHost, port), frame.size());
    expected += frame.size();
    QTRY_COMPARE_WITH_TIMEOUT(corrections.vehicleBytesSubmitted(), expected, TestTimeout::mediumMs());
    settings->correctionSource()->setRawValue(GPSCorrectionSettings::Ntrip);
    ntripSettings->ntripServerConnectEnabled()->setRawValue(true);
    QTRY_COMPARE_WITH_TIMEOUT(stream->startCount, 1, TestTimeout::mediumMs());
    stream->simulateRtcmData(frame);
    expected += frame.size();
    QTRY_COMPARE_WITH_TIMEOUT(corrections.vehicleBytesSubmitted(), expected, TestTimeout::mediumMs());
    ntripSettings->ntripServerConnectEnabled()->setRawValue(false);
    QTRY_COMPARE_WITH_TIMEOUT(ntrip.connectionStatus(), NTRIPManager::ConnectionStatus::Disconnected, TestTimeout::mediumMs());
    settings->correctionSource()->setRawValue(GPSCorrectionSettings::LocalReceiver);
    submitNow(local, frame);
    expected += frame.size();
    QCOMPARE(corrections.vehicleBytesSubmitted(), expected);
    settings->correctionSource()->setRawValue(GPSCorrectionSettings::Udp);
    QCOMPARE(sender.writeDatagram(frame, QHostAddress::LocalHost, port), frame.size());
    expected += frame.size();
    QTRY_COMPARE_WITH_TIMEOUT(corrections.vehicleBytesSubmitted(), expected, TestTimeout::mediumMs());
    QCOMPARE(ntrip.connectionStats()->bytesReceived(), quint64(frame.size()));
    QCOMPARE(sequences, QList<uint8_t>({0, 1, 2, 3, 4}));
    QCOMPARE(submitted.size(), sequences.size());
    QCOMPARE(udpInputPort(corrections), port);
    corrections.shutdown();
    QCOMPARE(udpInputPort(corrections), 0);
    submitNow(local, frame);
    QCOMPARE(corrections.vehicleBytesSubmitted(), expected);
    QCOMPARE(submitted.size(), sequences.size());
}

void GPSCorrectionManagerTest::_udpSettingsAndShutdown()
{
    auto* settings = SettingsManager::instance()->gpsCorrectionSettings();
    configureUdp(settings, 0);
    GPSCorrectionManager corrections;
    corrections.rtcmMavlink()->setOutputProvider([]() { return QList<RTCMMAVLink::Output>{{.send = [](const GPSRTCMPacket&) { return true; }}}; });
    GPSSettingsBindings::bindCorrections(settings, &corrections);
    const quint16 port = udpInputPort(corrections);
    QVERIFY(port);
    QUdpSocket sender;
    const QByteArray frame = GPSTest::rtcmMessage(1005, 30);
    QCOMPARE(sender.writeDatagram(frame, QHostAddress::LocalHost, port), frame.size());
    quint64 expected = frame.size();
    QTRY_COMPARE_WITH_TIMEOUT(corrections.vehicleBytesSubmitted(), expected, TestTimeout::mediumMs());

    // Another port rebinds the input.
    const quint16 nextPort = _listenOnUnusedPort(settings, corrections);
    QVERIFY(nextPort);
    QVERIFY(nextPort != port);

    QCOMPARE(sender.writeDatagram(frame, QHostAddress::LocalHost, nextPort), frame.size());
    expected += frame.size();
    QTRY_COMPARE_WITH_TIMEOUT(corrections.vehicleBytesSubmitted(), expected, TestTimeout::mediumMs());

    settings->rtcmUdpInputEnabled()->setRawValue(false);
    QCOMPARE(udpInputPort(corrections), 0);
    // Other sources remain available when UDP input is disabled.
    const auto ntrip = corrections.openSource(GPSCorrectionSettings::Ntrip, {});
    submitNow(ntrip, frame);
    expected += frame.size();
    QCOMPARE(corrections.vehicleBytesSubmitted(), expected);

    settings->rtcmUdpInputEnabled()->setRawValue(true);
    settings->correctionSource()->setRawValue(GPSCorrectionSettings::Udp);
    QCOMPARE(sender.writeDatagram(frame, QHostAddress::LocalHost, nextPort), frame.size());
    expected += frame.size();
    QTRY_COMPARE_WITH_TIMEOUT(corrections.vehicleBytesSubmitted(), expected, TestTimeout::mediumMs());

    corrections.shutdown();
    corrections.shutdown();
    settings->rtcmUdpInputEnabled()->setRawValue(false);
    settings->rtcmUdpInputEnabled()->setRawValue(true);
    QCOMPARE(udpInputPort(corrections), 0);
}

void GPSCorrectionManagerTest::_udpInputRetriesUnavailablePort()
{
    QUdpSocket holder;
    QVERIFY(holder.bind(QHostAddress::Any, 0, QUdpSocket::DontShareAddress));
    const quint16 port = holder.localPort();
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    QSignalSpy changes(&corrections, &GPSCorrectionManager::udpInputChanged);

    expectLogMessage("GPS.Corrections.GPSCorrectionManager", QtWarningMsg, QRegularExpression(QStringLiteral("UDP correction input unavailable:.*%1").arg(port)));
    corrections.setConfiguration({.udpInput = {.enabled = true, .port = port}, .udpOutput = {}});
    verifyExpectedLogMessage();
    QVERIFY(corrections.udpInputError().contains(QString::number(port)));
    QCOMPARE(udpInputPort(corrections), 0);
    QCOMPARE(changes.size(), 1);

    // Each tick retries; a repeated failure neither warns nor notifies again.
    QVERIFY(advanceTick(scheduler));
    QCOMPARE(changes.size(), 1);

    holder.close();
    QVERIFY(advanceTick(scheduler));
    QVERIFY(corrections.udpInputError().isEmpty());
    QCOMPARE(udpInputPort(corrections), port);
    QCOMPARE(changes.size(), 2);

    QList<QByteArray> sent;
    captureVehiclePackets(corrections, sent);
    const QByteArray frame = GPSTest::rtcmMessage(1005, 20);
    QUdpSocket sender;
    QCOMPARE(sender.writeDatagram(frame, QHostAddress::LocalHost, port), frame.size());
    QTRY_COMPARE_WITH_TIMEOUT(sent, QList<QByteArray>{frame}, TestTimeout::mediumMs());

    corrections.setConfiguration({.udpInput = {.enabled = false, .port = port}, .udpOutput = {}});
    QCOMPARE(udpInputPort(corrections), 0);
    QCOMPARE(changes.size(), 3);
}

void GPSCorrectionManagerTest::_casterServesSelectedStream()
{
    QTcpServer holder;
    QVERIFY(holder.listen(QHostAddress::Any, 0));
    const quint16 port = holder.serverPort();
    CorrectionFixture fixture;
    GPSCorrectionManager& corrections = fixture.corrections;
    QSignalSpy changes(&corrections, &GPSCorrectionManager::casterChanged);
    const GPSCorrectionManager::Configuration enabled{.udpInput = {}, .udpOutput = {}, .caster = {.enabled = true, .port = port, .password = QStringLiteral("secret")}};

    expectLogMessage("GPS.Corrections.GPSCorrectionManager", QtWarningMsg, QRegularExpression(QStringLiteral("NTRIP caster unavailable:.*%1").arg(port)));
    corrections.setConfiguration(enabled);
    verifyExpectedLogMessage();
    QVERIFY(corrections.casterError().contains(QString::number(port)));
    QVERIFY(!corrections.casterListening());
    // Each tick retries; a repeated failure neither warns nor notifies again.
    QVERIFY(advanceTick(fixture.scheduler));
    QCOMPARE(changes.size(), 1);
    holder.close();
    QVERIFY(advanceTick(fixture.scheduler));
    QVERIFY(corrections.casterError().isEmpty());
    QVERIFY(corrections.casterListening());
    QCOMPARE(changes.size(), 2);

    QTcpSocket client;
    client.connectToHost(QHostAddress::LocalHost, port);
    client.write("GET /QGC HTTP/1.0\r\nAuthorization: Basic " + QByteArray("user:secret").toBase64() + "\r\n\r\n");
    QTRY_COMPARE_WITH_TIMEOUT(corrections.casterClientCount(), 1, TestTimeout::mediumMs());
    QCOMPARE(changes.size(), 3);

    // Automatic routing prefers the local base, so NTRIP clients get the same stream as vehicles.
    const auto local = corrections.openSource(GPSCorrectionSettings::LocalReceiver, {});
    const QByteArray selected = rtcmMessage(1005, 20);
    local->submit(selected, fixture.scheduler.nowMs());
    fixture.submit(rtcmMessage(1077, 30));
    const QByteArray expected = "ICY 200 OK\r\n\r\n" + selected;
    QTRY_VERIFY_WITH_TIMEOUT(client.bytesAvailable() >= expected.size(), TestTimeout::mediumMs());

    corrections.setConfiguration({});
    QVERIFY(!corrections.casterListening());
    QTRY_COMPARE_WITH_TIMEOUT(client.state(), QAbstractSocket::UnconnectedState, TestTimeout::mediumMs());
    QCOMPARE(client.readAll(), expected);

    corrections.setConfiguration(enabled);
    QVERIFY(corrections.casterListening());
    corrections.shutdown();
    QVERIFY(!corrections.casterListening());
}

void GPSCorrectionManagerTest::_casterNeedsPassword()
{
    GPSCorrectionManager corrections;
    QSignalSpy changes(&corrections, &GPSCorrectionManager::casterChanged);
    corrections.setConfiguration({.udpInput = {}, .udpOutput = {}, .caster = {.enabled = true}});
    QVERIFY(!corrections.casterListening());
    QVERIFY(corrections.casterError().contains(QStringLiteral("password")));
    QCOMPARE(changes.size(), 1);
    corrections.setConfiguration({});
    QVERIFY(corrections.casterError().isEmpty());
    QCOMPARE(changes.size(), 2);
}

void GPSCorrectionManagerTest::_settingsOwnRouting_data()
{
    QTest::addColumn<int>("configuredSource");
    // Unknown when every source category is routed.
    QTest::addColumn<GPSCorrectionSettings::CorrectionSource>("routedSource");
    QTest::newRow("automatic") << int(GPSCorrectionSettings::HighestPriority) << GPSCorrectionSettings::HighestPriority;
    QTest::newRow("local") << int(GPSCorrectionSettings::LocalReceiver) << GPSCorrectionSettings::LocalReceiver;
    QTest::newRow("ntrip") << int(GPSCorrectionSettings::Ntrip) << GPSCorrectionSettings::Ntrip;
    QTest::newRow("udp") << int(GPSCorrectionSettings::Udp) << GPSCorrectionSettings::Udp;
}

void GPSCorrectionManagerTest::_settingsOwnRouting()
{
    QFETCH(int, configuredSource);
    QFETCH(GPSCorrectionSettings::CorrectionSource, routedSource);
    auto* settings = SettingsManager::instance()->gpsCorrectionSettings();
    settings->rtcmUdpInputEnabled()->setRawValue(false);
    settings->rtcmUdpOutputEnabled()->setRawValue(false);
    settings->correctionSource()->setRawValue(configuredSource);
    GPSCorrectionManager corrections;
    QList<QByteArray> sent;
    captureVehiclePackets(corrections, sent);
    GPSSettingsBindings::bindCorrections(settings, &corrections);
    for (const auto source : {GPSCorrectionSettings::LocalReceiver, GPSCorrectionSettings::Ntrip, GPSCorrectionSettings::Udp}) {
        const auto handle = corrections.openSource(source, {});
        const auto frame = GPSTest::rtcmMessage(1005, 10 * static_cast<int>(source));
        submitNow(handle, frame);
        QCOMPARE(sent.contains(frame), routedSource == GPSCorrectionSettings::HighestPriority || routedSource == source);
    }

    // A changed setting applies at once.
    sent.clear();
    settings->correctionSource()->setRawValue(GPSCorrectionSettings::Ntrip);
    const auto localSource = corrections.openSource(GPSCorrectionSettings::LocalReceiver, {});
    const auto ntripSource = corrections.openSource(GPSCorrectionSettings::Ntrip, {});
    const auto local = GPSTest::rtcmMessage(1005, 20);
    const auto ntrip = GPSTest::rtcmMessage(1077, 20);
    submitNow(localSource, local);
    submitNow(ntripSource, ntrip);
    QCOMPARE(sent, QList<QByteArray>{ntrip});
}

void GPSCorrectionManagerTest::_udpOutputForwardsSelectedStream()
{
    auto* settings = SettingsManager::instance()->gpsCorrectionSettings();
    settings->rtcmUdpInputEnabled()->setRawValue(false);
    settings->correctionSource()->setRawValue(GPSCorrectionSettings::HighestPriority);
    QUdpSocket destination;
    QVERIFY(destination.bind(QHostAddress::LocalHost, 0));
    configureUdpOutput(settings, QStringLiteral("127.0.0.1"), destination.localPort());
    GPSCorrectionManager corrections;
    GPSSettingsBindings::bindCorrections(settings, &corrections);
    QVERIFY(corrections.udpOutputError().isEmpty());
    const auto local = corrections.openSource(GPSCorrectionSettings::LocalReceiver, {});
    const auto ntrip = corrections.openSource(GPSCorrectionSettings::Ntrip, {});
    const auto localData = GPSTest::rtcmMessage(1005, 20);
    const auto ntripData = GPSTest::rtcmMessage(1077, 30);
    const auto receive = [&destination]() { return destination.waitForReadyRead(TestTimeout::mediumMs()) ? destination.receiveDatagram().data() : QByteArray(); };

    // Automatic routing prefers the local base, so UDP forwards the same stream as vehicles receive.
    submitNow(local, localData);
    submitNow(ntrip, ntripData);
    QCOMPARE(receive(), localData);

    settings->correctionSource()->setRawValue(GPSCorrectionSettings::Ntrip);
    submitNow(ntrip, ntripData);
    QCOMPARE(receive(), ntripData);

    // Disabling the output stops forwarding. Loopback delivers in order, so the marker arriving next shows nothing was
    // sent before it.
    const auto marker = GPSTest::rtcmMessage(1230, 8);
    settings->rtcmUdpOutputEnabled()->setRawValue(false);
    submitNow(ntrip, ntripData);
    settings->rtcmUdpOutputEnabled()->setRawValue(true);
    submitNow(ntrip, marker);
    QCOMPARE(receive(), marker);
}

void GPSCorrectionManagerTest::_udpOutputReportsSendFailure()
{
    QUdpSocket destination;
    QVERIFY(destination.bind(QHostAddress::LocalHost, 0));
    const quint16 port = destination.localPort();
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    corrections.setConfiguration({.udpInput = {}, .udpOutput = {.enabled = true, .address = QStringLiteral("127.0.0.1"), .port = port}});
    QSignalSpy changes(&corrections, &GPSCorrectionManager::udpOutputChanged);
    const auto source = corrections.openSource(GPSCorrectionSettings::Ntrip, {});

    const auto* forwarding = udpForwarding(corrections);
    QVERIFY(forwarding);
    const QByteArray oversized(70000, '\0');
    const QRegularExpression warning(QStringLiteral("UDP forward failed"));
    expectLogMessage("Utilities.UdpForwarder", QtWarningMsg, warning);
    source->submit(oversized, scheduler.nowMs());
    verifyExpectedLogMessage();
    const auto error = corrections.udpOutputError();
    QVERIFY(error.contains(QStringLiteral("127.0.0.1")));
    QVERIFY(error.contains(QString::number(port)));
    QVERIFY(!forwarding->errorString().isEmpty());
    QVERIFY(error.endsWith(forwarding->errorString()));
    source->submit(oversized, scheduler.nowMs());
    QCOMPARE(changes.size(), 1);

    const auto frame = rtcmMessage(1005);
    source->submit(frame, scheduler.nowMs());
    QVERIFY(corrections.udpOutputError().isEmpty());
    QCOMPARE(changes.size(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(destination.hasPendingDatagrams(), TestTimeout::mediumMs());
    QCOMPARE(destination.receiveDatagram().data(), frame);

    expectLogMessage("Utilities.UdpForwarder", QtWarningMsg, warning);
    source->submit(oversized, scheduler.nowMs());
    verifyExpectedLogMessage();
    corrections.setConfiguration({});
    QVERIFY(corrections.udpOutputError().isEmpty());
    QCOMPARE(changes.size(), 4);
}

void GPSCorrectionManagerTest::_udpOutputSkipsOwnInput()
{
    auto* settings = SettingsManager::instance()->gpsCorrectionSettings();
    configureUdp(settings, 0);
    GPSCorrectionManager corrections;
    GPSSettingsBindings::bindCorrections(settings, &corrections);
    const quint16 port = _listenOnUnusedPort(settings, corrections);
    QVERIFY(port);
    QSignalSpy outputChanges(&corrections, &GPSCorrectionManager::udpOutputChanged);
    expectLogMessage("GPS.Corrections.GPSCorrectionManager", QtWarningMsg, QRegularExpression(QStringLiteral("own UDP input port")));
    configureUdpOutput(settings, QStringLiteral("127.0.0.1"), port);
    verifyExpectedLogMessage();
    QVERIFY(!udpForwarding(corrections)->isEnabled());
    QVERIFY(corrections.udpOutputError().contains(QString::number(port)));
    QCOMPARE(outputChanges.size(), 1);
    const auto ntrip = corrections.openSource(GPSCorrectionSettings::Ntrip, {});
    const auto frame = GPSTest::rtcmMessage(1005, 20);

    // Disabling the input removes the loop, so forwarding starts.
    settings->rtcmUdpInputEnabled()->setRawValue(false);
    QVERIFY(corrections.udpOutputError().isEmpty());
    QCOMPARE(outputChanges.size(), 2);
    QUdpSocket destination;
    QVERIFY(destination.bind(QHostAddress::LocalHost, port, QUdpSocket::DontShareAddress));
    submitNow(ntrip, frame);
    QTRY_VERIFY_WITH_TIMEOUT(destination.hasPendingDatagrams(), TestTimeout::mediumMs());
    QCOMPARE(destination.receiveDatagram().data(), frame);
    destination.close();

    // Re-enabling the input restores the loop, so active forwarding stops.
    expectLogMessage("GPS.Corrections.GPSCorrectionManager", QtWarningMsg, QRegularExpression(QStringLiteral("own UDP input port")));
    settings->rtcmUdpInputEnabled()->setRawValue(true);
    verifyExpectedLogMessage();
    QVERIFY(!udpForwarding(corrections)->isEnabled());
    QVERIFY(!corrections.udpOutputError().isEmpty());
}

void GPSCorrectionManagerTest::_udpOutputSkipsHostTargets_data()
{
    QTest::addColumn<QString>("target");
    QNetworkAddressEntry local;
    for (const QNetworkInterface& interface : QNetworkInterface::allInterfaces()) {
        for (const QNetworkAddressEntry& entry : interface.addressEntries()) {
            if (local.ip().isNull() && entry.ip().protocol() == QAbstractSocket::IPv4Protocol && !entry.ip().isLoopback() && !entry.broadcast().isNull()) {
                local = entry;
            }
        }
    }
    // Rows without a non-loopback IPv4 interface are empty and skipped.
    const bool hasLocal = !local.ip().isNull();
    // The IPv4-mapped form of a local address reaches the dual-stack input as the address itself does.
    QTest::newRow("mapped-local") << (hasLocal ? QStringLiteral("::ffff:") + local.ip().toString() : QString());
    QTest::newRow("subnet-broadcast") << (hasLocal ? local.broadcast().toString() : QString());
    QTest::newRow("broadcast") << QStringLiteral("255.255.255.255");
    QTest::newRow("unspecified-ipv4") << QStringLiteral("0.0.0.0");
    QTest::newRow("unspecified-ipv6") << QStringLiteral("::");
    QTest::newRow("multicast-ipv4") << QStringLiteral("239.255.0.1");
    QTest::newRow("multicast-ipv6") << QStringLiteral("ff02::1");
    QTest::newRow("zoned-loopback") << QStringLiteral("::1%1");
}

void GPSCorrectionManagerTest::_udpOutputSkipsHostTargets()
{
    QFETCH(QString, target);
    if (target.isEmpty()) {
        QSKIP("This host has no non-loopback IPv4 interface");
    }
    auto* settings = SettingsManager::instance()->gpsCorrectionSettings();
    configureUdp(settings, 0);
    GPSCorrectionManager corrections;
    GPSSettingsBindings::bindCorrections(settings, &corrections);
    const quint16 port = _listenOnUnusedPort(settings, corrections);
    QVERIFY(port);
    expectLogMessage("GPS.Corrections.GPSCorrectionManager", QtWarningMsg, QRegularExpression(QStringLiteral("own UDP input port")));
    configureUdpOutput(settings, target, port);
    verifyExpectedLogMessage();
    QVERIFY(!udpForwarding(corrections)->isEnabled());
    const auto error = corrections.udpOutputError();
    QVERIFY2(error.contains(target) && error.contains(QString::number(port)), qPrintable(error));
}

void GPSCorrectionManagerTest::_udpOutputEndpointChanges_data()
{
    QTest::addColumn<QString>("initialAddress");
    QTest::addColumn<QString>("address");
    QTest::addColumn<quint16>("port");
    QTest::addColumn<bool>("expectedEnabled");
    const quint16 port = 13320;
    QTest::newRow("same-ipv4") << QStringLiteral("127.0.0.1") << QStringLiteral("127.0.0.1") << port << true;
    QTest::newRow("equivalent-ipv6") << QStringLiteral("::1") << QStringLiteral("0:0:0:0:0:0:0:1") << port << true;
    QTest::newRow("changed-address") << QStringLiteral("127.0.0.1") << QStringLiteral("127.0.0.2") << port << true;
    QTest::newRow("changed-port") << QStringLiteral("127.0.0.1") << QStringLiteral("127.0.0.1") << quint16(port + 1) << true;
    QTest::newRow("mapped-ipv4") << QStringLiteral("127.0.0.1") << QStringLiteral("::ffff:127.0.0.1") << port << true;
    QTest::newRow("loopback-protocol") << QStringLiteral("::1") << QStringLiteral("127.0.0.1") << port << true;
    QTest::newRow("empty-address") << QStringLiteral("127.0.0.1") << QString() << port << false;
    QTest::newRow("hostname") << QStringLiteral("127.0.0.1") << QStringLiteral("localhost") << port << false;
    QTest::newRow("zero-port") << QStringLiteral("127.0.0.1") << QStringLiteral("127.0.0.1") << quint16(0) << false;
}

void GPSCorrectionManagerTest::_udpOutputEndpointChanges()
{
    QFETCH(QString, initialAddress);
    QFETCH(QString, address);
    QFETCH(quint16, port);
    QFETCH(bool, expectedEnabled);
    auto* settings = SettingsManager::instance()->gpsCorrectionSettings();
    settings->rtcmUdpInputEnabled()->setRawValue(false);
    configureUdpOutput(settings, initialAddress, 13320);
    GPSCorrectionManager corrections;
    GPSSettingsBindings::bindCorrections(settings, &corrections);
    const UdpForwarder* const forwarding = udpForwarding(corrections);
    QVERIFY(forwarding->isEnabled());

    if (!expectedEnabled) {
        expectLogMessage("Utilities.UdpForwarder", QtWarningMsg, QRegularExpression(QStringLiteral("Invalid UDP forward config:")));
    }
    settings->rtcmUdpOutputAddress()->setRawValue(address);
    settings->rtcmUdpOutputPort()->setRawValue(port);
    if (!expectedEnabled) {
        verifyExpectedLogMessage();
    }
    QCOMPARE(forwarding->isEnabled(), expectedEnabled);
    QCOMPARE(corrections.udpOutputError().isEmpty(), expectedEnabled);
    if (expectedEnabled) {
        QCOMPARE(QHostAddress(forwarding->address()), QHostAddress(address));
        QCOMPARE(forwarding->port(), port);
    }
}

void GPSCorrectionManagerTest::_sourceTopologyDoesNotNotifyOnCounters()
{
    using State = GPSCorrectionManager::State;
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    QSignalSpy topology(&corrections, &GPSCorrectionManager::stateChanged);
    auto ntrip = corrections.openSource(GPSCorrectionSettings::Ntrip, QStringLiteral("caster/mount"));
    const auto frame = GPSTest::rtcmMessage(1005, 20);
    ntrip->submit(frame, scheduler.nowMs());
    // The state publishes in batches, together with its notification.
    QCOMPARE(corrections.state(), State::Inactive);
    QCOMPARE(topology.size(), 0);
    QVERIFY(advanceDiagnostics(scheduler));
    QCOMPARE(topology.size(), 1);
    QCOMPARE(corrections.state(), State::Fresh);
    QCOMPARE(corrections.selectedStream().instanceId, QStringLiteral("caster/mount"));
    ntrip->submit(frame, scheduler.nowMs());
    QVERIFY(advanceDiagnostics(scheduler));
    QCOMPARE(topology.size(), 1);
    ntrip.reset();
    QCOMPARE(corrections.state(), State::Fresh);
    QCOMPARE(topology.size(), 1);
    QVERIFY(advanceTick(scheduler));
    QCOMPARE(topology.size(), 2);
    QCOMPARE(corrections.state(), State::Inactive);
    QCOMPARE(corrections.selectedStream(), GPSCorrectionStream{});
}

void GPSCorrectionManagerTest::_messageCountsFollowSelection()
{
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    QSignalSpy changes(&corrections, &GPSCorrectionManager::messageCountsChanged);
    auto udp = corrections.openSource(GPSCorrectionSettings::Udp, QStringLiteral("peer"));
    const auto local = corrections.openSource(GPSCorrectionSettings::LocalReceiver, {});
    const auto frame = rtcmMessage(1077);
    udp->submit(frame, scheduler.nowMs());
    udp->submit(frame, scheduler.nowMs());
    udp->submit(rtcmMessage(1087), scheduler.nowMs(), QStringLiteral("other-peer"));
    local->submit(rtcmMessage(1005), scheduler.nowMs());
    QVERIFY(advanceDiagnostics(scheduler));
    QCOMPARE(corrections.messageCounts(), (QList<RTCMMessageCount>{{1077, 2}}));
    QCOMPARE(changes.size(), 1);

    // The higher-priority receiver takes over only after the hold-down.
    QVERIFY(scheduler.advanceBy(GPSCorrectionSelector::SWITCH_HOLD_DOWN));
    QCOMPARE(changes.size(), 1);
    local->submit(rtcmMessage(1005), scheduler.nowMs());
    QVERIFY(advanceDiagnostics(scheduler));
    QCOMPARE(corrections.messageCounts(), (QList<RTCMMessageCount>{{1005, 1}}));
    QCOMPARE(corrections.selectedBytesPerSecond(), 0ULL);

    corrections.setConfiguration({.source = GPSCorrectionSettings::Udp, .udpInput = {}, .udpOutput = {}});
    QVERIFY(corrections.messageCounts().isEmpty());
    udp->submit(frame, scheduler.nowMs());
    QVERIFY(advanceDiagnostics(scheduler));
    udp.reset();
    udp = corrections.openSource(GPSCorrectionSettings::Udp, QStringLiteral("peer"));
    udp->submit(frame, scheduler.nowMs());
    QVERIFY(advanceDiagnostics(scheduler));
    QCOMPARE(corrections.messageCounts(), (QList<RTCMMessageCount>{{1077, 1}}));

    // No refresh sees the intervening stale state when the same sender resumes between ticks.
    QVERIFY(scheduler.advanceBy(GPSCorrectionSelector::FRESHNESS_TIMEOUT - std::chrono::milliseconds(100)));
    udp->submit(rtcmMessage(1087), scheduler.nowMs());
    QVERIFY(advanceDiagnostics(scheduler));
    QCOMPARE(corrections.messageCounts(), (QList<RTCMMessageCount>{{1087, 1}}));
    corrections.shutdown();
    QVERIFY(corrections.messageCounts().isEmpty());
}

void GPSCorrectionManagerTest::_messageIntervalsUseReceiptTimes()
{
    ManualScheduler scheduler(nullptr, 10000000);
    GPSCorrectionManager corrections(nullptr, &scheduler);
    const auto source = corrections.openSource(GPSCorrectionSettings::Ntrip, {});
    const auto frame = rtcmMessage(1077);
    // Each network read delivers two frames. A late fragment must not move the rate window backwards.
    for (const int age : {4000, 4000, 2000, 2000, 0, 0, 500}) {
        source->submit(frame, scheduler.nowMs() - age);
    }
    QVERIFY(advanceDiagnostics(scheduler));
    QCOMPARE(corrections.messageCounts(), (QList<RTCMMessageCount>{{1077, 7, 1.0}}));
    for (int i = 0; i < 8; ++i) {
        QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(200)));
        source->submit(frame, scheduler.nowMs());
    }
    QVERIFY(advanceDiagnostics(scheduler));
    QCOMPARE(corrections.messageCounts(), (QList<RTCMMessageCount>{{1077, 15, 0.2}}));
}

void GPSCorrectionManagerTest::_messageRateRestartsBetweenRefreshes()
{
    using namespace std::chrono_literals;
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    const auto source = corrections.openSource(GPSCorrectionSettings::Ntrip, {});
    const auto frame = rtcmMessage(1077);
    source->submit(frame, scheduler.nowMs());
    QVERIFY(scheduler.advanceBy(200ms));
    source->submit(frame, scheduler.nowMs());
    QVERIFY(advanceDiagnostics(scheduler));
    QCOMPARE(corrections.messageCounts(), (QList<RTCMMessageCount>{{1077, 2, 0.2}}));

    // Resume after the 1.6 s rate timeout but before the next one-second refresh.
    QVERIFY(scheduler.advanceBy(1600ms));
    source->submit(frame, scheduler.nowMs());
    QVERIFY(advanceDiagnostics(scheduler));
    QCOMPARE(corrections.messageCounts(), (QList<RTCMMessageCount>{{1077, 3}}));
    QVERIFY(advanceDiagnostics(scheduler));
    source->submit(frame, scheduler.nowMs());
    QVERIFY(advanceDiagnostics(scheduler));
    QCOMPARE(corrections.messageCounts(), (QList<RTCMMessageCount>{{1077, 4, 0.2}}));
}

void GPSCorrectionManagerTest::_messageRateForLargeBatches()
{
    using namespace std::chrono_literals;
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    const auto source = corrections.openSource(GPSCorrectionSettings::Udp, {});
    const auto frame = rtcmMessage(1077);
    const auto batch = [&](int size) {
        for (int i = 0; i < size; ++i) {
            source->submit(frame, scheduler.nowMs());
        }
    };
    batch(8);
    QVERIFY(advanceDiagnostics(scheduler));
    QCOMPARE(corrections.messageCounts(), (QList<RTCMMessageCount>{{1077, 8}}));
    QVERIFY(scheduler.advanceBy(1900ms));
    batch(8);
    QVERIFY(advanceDiagnostics(scheduler));
    QCOMPARE(corrections.messageCounts(), (QList<RTCMMessageCount>{{1077, 16, 0.25}}));
    QVERIFY(scheduler.advanceBy(1900ms));
    batch(12);
    QVERIFY(advanceDiagnostics(scheduler));
    QCOMPARE(corrections.messageCounts(), (QList<RTCMMessageCount>{{1077, 28, 0.2}}));
}

void GPSCorrectionManagerTest::_legacySatelliteCounts()
{
    CorrectionFixture fixture;
    fixture.submit(rtcmLegacyObservation(1004, 11));
    fixture.submit(rtcmLegacyObservation(1012, 7));
    QVERIFY(advanceDiagnostics(fixture.scheduler));
    QCOMPARE(fixture.corrections.streamContent(), QStringLiteral(u"GPS\u00a011, GLONASS\u00a07"));
    fixture.submit(rtcmLegacyObservation(1001, 8));
    fixture.submit(rtcmLegacyObservation(1009, 0));
    QVERIFY(advanceDiagnostics(fixture.scheduler));
    QCOMPARE(fixture.corrections.streamContent(), QStringLiteral(u"GPS\u00a08, GLONASS\u00a07"));
}

void GPSCorrectionManagerTest::_referenceChanges()
{
    CorrectionFixture fixture;
    auto& corrections = fixture.corrections;
    QSignalSpy changes(&corrections, &GPSCorrectionManager::referenceChanged);
    fixture.submit(rtcmEquatorStation(0));
    QVERIFY(advanceDiagnostics(fixture.scheduler));
    QCOMPARE(changes.count(), 1);
    fixture.submit(rtcmEquatorStation(0, false, 15000));
    fixture.submit(rtcmEquatorStation(0));
    QVERIFY(advanceDiagnostics(fixture.scheduler));
    QCOMPARE(changes.count(), 1);
    fixture.submit(rtcmEquatorStation(10000));
    QVERIFY(advanceDiagnostics(fixture.scheduler));
    QCOMPARE(changes.count(), 2);
    fixture.submit(rtcmStation1006());
    fixture.submit(rtcmEquatorStation(10000));
    QVERIFY(advanceDiagnostics(fixture.scheduler));
    QCOMPARE(changes.count(), 3);
    QCOMPARE(corrections.stationStatus().previousId, 4095);

    // Reopen the same endpoint between refreshes with identical coordinates.
    const auto published = corrections.referenceRevision();
    fixture.source.reset();
    fixture.source = corrections.openSource(GPSCorrectionSettings::Ntrip, {});
    fixture.submit(rtcmEquatorStation(10000));
    const auto incoming = corrections.currentReferenceRevision();
    QVERIFY(incoming != published);
    QCOMPARE(corrections.referenceRevision(), published);
    QCOMPARE(changes.count(), 3);
    QVERIFY(advanceDiagnostics(fixture.scheduler));
    QCOMPARE(corrections.referenceRevision(), incoming);
    QCOMPARE(changes.count(), 4);
    QCOMPARE(corrections.stationStatus().previousId, -1);
}

void GPSCorrectionManagerTest::_stationReportsFollowObservations()
{
    using namespace std::chrono_literals;
    CorrectionFixture fixture;
    auto& corrections = fixture.corrections;
    QSignalSpy changes(&corrections, &GPSCorrectionManager::stationStatusChanged);
    fixture.submit(rtcmMsmFrame(1077, 5));
    fixture.submit(rtcmStation1006());  // Pending metadata for the next station.
    QVERIFY(advanceDiagnostics(fixture.scheduler));
    QCOMPARE(corrections.stationStatus().id, 0);
    QCOMPARE(corrections.stationStatus().positionAgeSeconds, -1);
    QVERIFY(!corrections.basePosition().isValid());
    fixture.submit(rtcmMsmFrame(1077, 6));
    QVERIFY(advanceDiagnostics(fixture.scheduler));
    QCOMPARE(changes.size(), 1);

    const auto next = rtcmMsmFrame(1077, {.satelliteMask = 3, .stationId = 4095});
    QVERIFY(fixture.streamFor(59s, {}, {next}));
    QCOMPARE(corrections.stationStatus().id, 4095);
    QCOMPARE(corrections.stationStatus().previousId, 0);
    QCOMPARE(corrections.stationStatus().antennaHeightMeters, 3.2769);
    QCOMPARE(corrections.stationStatus().positionAgeSeconds, 59);
    QVERIFY(corrections.basePosition().isValid());
    QVERIFY(fixture.streamFor(1s, {}, {next}));
    QCOMPARE(corrections.stationStatus().positionAgeSeconds, 60);
    QCOMPARE(corrections.stationStatus().antennaHeightMeters, -1.);
    QVERIFY(!corrections.basePosition().isValid());
    QCOMPARE(corrections.state(), GPSCorrectionManager::State::Fresh);

    fixture.submit(rtcmEquatorStation(0, true, 0, 4095));
    QVERIFY(advanceDiagnostics(fixture.scheduler));
    QCOMPARE(corrections.stationStatus().antennaHeightMeters, 0.);
    QCOMPARE(corrections.stationStatus().positionAgeSeconds, 0);
    QVERIFY(corrections.basePosition().isValid());
    QVERIFY(fixture.scheduler.advanceBy(GPSCorrectionSelector::FRESHNESS_TIMEOUT + 1s));
    QCOMPARE(corrections.stationStatus(), RTCMStationStatus{});
}

void GPSCorrectionManagerTest::_describesWhatTheStreamCarries()
{
    using namespace std::chrono_literals;
    CorrectionFixture fixture;
    auto& corrections = fixture.corrections;
    QSignalSpy changes(&corrections, &GPSCorrectionManager::streamContentChanged);
    const QList<CorrectionFixture::Observation> observations{{1077, 11}, {1087, 6}};
    const QByteArray station = rtcmStation1005();
    const QByteArray biases = rtcmMessage(1230, 8);
    const auto window = std::chrono::duration_cast<std::chrono::seconds>(RTCMStreamContent::WINDOW);
    QCOMPARE(corrections.streamContent(), QString());
    QCOMPARE(corrections.streamWarning(), QString());

    // The constellations of the stream and the satellites of their latest epoch, without a warning while the stream
    // is young.
    QVERIFY(fixture.streamFor(1s, {{1077, 9}, {1087, 6}}));
    QCOMPARE(corrections.streamContent(), QStringLiteral(u"GPS\u00a09, GLONASS\u00a06"));
    QCOMPARE(changes.size(), 1);
    QVERIFY(fixture.streamFor(1s, observations));
    QCOMPARE(corrections.streamContent(), QStringLiteral(u"GPS\u00a011, GLONASS\u00a06"));
    QCOMPARE(corrections.streamWarning(), QString());
    QCOMPARE(changes.size(), 2);

    // Observations without a base station position give no fix.
    QVERIFY(fixture.streamFor(window, observations));
    QVERIFY2(corrections.streamWarning().contains(QStringLiteral("1005 or 1006")), qPrintable(corrections.streamWarning()));
    QCOMPARE(changes.size(), 3);

    // With the position, what is left to say is that the GLONASS observations lack their biases.
    QVERIFY(fixture.streamFor(1s, observations, {station}));
    QVERIFY2(corrections.streamWarning().contains(QStringLiteral("1230")), qPrintable(corrections.streamWarning()));
    QVERIFY(fixture.streamFor(1s, observations, {station, biases}));
    QCOMPARE(corrections.streamWarning(), QString());
    QCOMPARE(changes.size(), 5);

    // A stream that goes on with its station messages alone is still fresh, and carries nothing to fix with.
    QVERIFY(fixture.streamFor(window, {}, {station}));
    QCOMPARE(corrections.state(), GPSCorrectionManager::State::Fresh);
    QCOMPARE(corrections.streamContent(), QString());
    QVERIFY2(corrections.streamWarning().contains(QStringLiteral("no satellite observations")), qPrintable(corrections.streamWarning()));

    // What a stream carried is forgotten once it is no longer selected.
    QVERIFY(fixture.scheduler.advanceBy(GPSCorrectionSelector::FRESHNESS_TIMEOUT + 1s));
    QCOMPARE(corrections.state(), GPSCorrectionManager::State::Waiting);
    QCOMPARE(corrections.streamWarning(), QString());
    QVERIFY(fixture.streamFor(1s, {{1077, 9}}));
    QCOMPARE(corrections.streamContent(), QStringLiteral(u"GPS\u00a09"));
    QCOMPARE(corrections.streamWarning(), QString());
}

UT_REGISTER_TEST(GPSCorrectionManagerTest)
