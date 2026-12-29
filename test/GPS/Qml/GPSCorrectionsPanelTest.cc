#include "GPSCorrectionsPanelTest.h"

#include <chrono>
#include <memory>

#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtPositioning/QGeoCoordinate>
#include <QtQuick/QQuickItem>
#include <QtTest/QSignalSpy>

#include "Corrections/Support/CorrectionFixture.h"
#include "Fact.h"
#include "GPSCorrectionManager.h"
#include "GPSSettingsBindings.h"
#include "ManualScheduler.h"
#include "NTRIP/Support/MockNTRIPTransport.h"
#include "NTRIPManager.h"
#include "NTRIPSettings.h"
#include "NTRIPSourceTable.h"
#include "NTRIPSourceTableController.h"
#include "Protocols/Support/ProtocolTestPackets.h"
#include "QGCFormat.h"
#include "QmlObjectListModel.h"
#include "RTCM/Support/RTCMTestFrames.h"
#include "SettingsManager.h"
#include "Support/GPSQmlTestHelpers.h"
#include "Support/GPSTestHelpers.h"
#include "UnitsSettings.h"
#include "Vehicle.h"
#include "VehicleGPSFactGroup.h"

using namespace GPSTest;

namespace {

/// The NTRIP connection panel for @a manager inside @a window; null on failure, with the reason in lastError().
std::unique_ptr<QObject> createConnectionPanel(GPSTest::QmlEngine& engine, const GPSTest::QmlWindowFixture& window, NTRIPManager& manager, Fact& enabled)
{
    return engine.create(
        GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/NTRIP/NTRIPConnectionStatus.qml")),
        {{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())},
         {QStringLiteral("visible"), true},
         {QStringLiteral("ntripManager"), QVariant::fromValue(&manager)},
         {QStringLiteral("enabledFact"), QVariant::fromValue(&enabled)}});
}

}  // namespace

void GPSCorrectionsPanelTest::_correctionsStatusShowsVehicles()
{
    SettingsManager::instance()->unitsSettings()->horizontalDistanceUnits()->setRawValue(UnitsSettings::HorizontalDistanceUnitsMeters);
    Vehicle first(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    Vehicle second(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_TYPE_FIXED_WING);
    auto* gps = first.gpsFactGroup();
    QVERIFY(gps && second.gpsFactGroup());
    gps->setLiveUpdates(true);
    second.gpsFactGroup()->setLiveUpdates(true);
    GPSTest::CorrectionFixture fixture(GPSCorrectionSettings::Udp);
    auto& corrections = fixture.corrections;
    QmlObjectListModel vehicles;
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> status =
        engine.create(GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Corrections/CorrectionsStatus.qml")),
                      {{QStringLiteral("corrections"), QVariant::fromValue(&corrections)}, {QStringLiteral("vehicles"), QVariant::fromValue(&vehicles)}});
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* panel = qobject_cast<QQuickItem*>(status.get());
    const auto rows = [panel](const char* name) { return GPSTest::visibleItems(panel, name); };
    const auto rowTexts = [&rows](const char* name) {
        QStringList texts;
        for (const QQuickItem* row : rows(name)) {
            texts.append(row->property("label").toString() + QStringLiteral(": ") + row->property("labelText").toString());
        }
        return texts;
    };

    // Without a vehicle and before anything is sent, the panel says nothing about vehicles.
    QVERIFY(rows("correctionsQueuedToVehicles").isEmpty());
    QVERIFY(rows("correctionsVehicleFix").isEmpty());

    // The corrections queued to vehicle links are counted whatever source they come from.
    const QByteArray frame = GPSTest::rtcmMsmFrame(1077, 8);
    fixture.submit(frame);
    QCOMPARE(corrections.vehicleBytesSubmitted(), quint64(frame.size()));
    QCOMPARE(rowTexts("correctionsQueuedToVehicles"), QStringList{QStringLiteral("Queued to vehicle links: %1").arg(QGC::bigSizeToString(frame.size()))});

    auto* stats = status->findChild<QQuickItem*>(QStringLiteral("correctionsLinkFrames"));
    QVERIFY(stats && !stats->isVisible());
    fixture.links.first().rejectAt = 1;
    fixture.submit(frame);
    QVERIFY(stats->isVisible());
    QCOMPARE(stats->property("labelText").toString(), QStringLiteral("1 complete, 1 incomplete"));
    QCOMPARE(corrections.vehicleBytesSubmitted(), quint64(frame.size()));

    // A vehicle is listed with the fix its GPS reports, once it reports one.
    vehicles.append(&first);
    QCOMPARE(rowTexts("correctionsVehicleFix"), QStringList{QStringLiteral("Vehicle fix: Not reported")});
    gps->handleMessage(&first, GPSTest::gpsRawMessage({.fixType = GPS_FIX_TYPE_RTK_FIXED, .satellitesVisible = 14}));
    QCOMPARE(gps->lock()->enumStringValue(), QStringLiteral("3D RTK GPS Lock (fixed)"));
    QCOMPARE(rowTexts("correctionsVehicleFix"), QStringList{QStringLiteral("Vehicle fix: 3D RTK GPS Lock (fixed)")});

    // The baseline and the correction rate are shown while the vehicle reports them in GPS_RTK.
    QVERIFY(rows("correctionsVehicleBaseline").isEmpty());
    QVERIFY(rows("correctionsVehicleCorrectionRate").isEmpty());
    gps->handleMessage(&first, GPSTest::gpsRtkMessage());
    QCOMPARE(rowTexts("correctionsVehicleBaseline"), QStringList{QStringLiteral("RTK Baseline: 5.00 m")});
    QCOMPARE(rowTexts("correctionsVehicleCorrectionRate"), QStringList{QStringLiteral("RTK Correction Rate: 1 Hz")});

    QVERIFY(status->setProperty("activeVehicle", QVariant::fromValue(&first)));
    QVERIFY(status->setProperty("activeVehicleStatusShown", true));
    QVERIFY(rows("correctionsVehicleFix").isEmpty());
    QVERIFY(rows("correctionsVehicleBaseline").isEmpty());
    QVERIFY(rows("correctionsVehicleCorrectionRate").isEmpty());

    // Several vehicles are named by their IDs.
    second.gpsFactGroup()->handleMessage(&second, GPSTest::gpsRawMessage({.fixType = GPS_FIX_TYPE_3D_FIX}));
    vehicles.append(&second);
    QCOMPARE(rowTexts("correctionsVehicleFix"),
             QStringList({QStringLiteral("Vehicle %1 fix: 3D RTK GPS Lock (fixed)").arg(first.id()), QStringLiteral("Vehicle %1 fix: 3D Lock").arg(second.id())}));
    QVERIFY(rows("correctionsVehicleBaseline").isEmpty());
    QVERIFY(status->setProperty("activeVehicleStatusShown", false));
    QCOMPARE(rows("correctionsVehicleBaseline").size(), 1);

    vehicles.removeOne(&first);
    QCOMPARE(rowTexts("correctionsVehicleFix"), QStringList{QStringLiteral("Vehicle fix: 3D Lock")});
    QVERIFY(rows("correctionsVehicleBaseline").isEmpty());
    vehicles.clear();
}

void GPSCorrectionsPanelTest::_correctionsStatusShowsSelectedStream()
{
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> status =
        engine.create(GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Corrections/CorrectionsStatus.qml")), {{QStringLiteral("corrections"), QVariant::fromValue(&corrections)}});
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* source = status->findChild<QObject*>(QStringLiteral("correctionsSelectedSource"));
    auto* stream = status->findChild<QObject*>(QStringLiteral("correctionsSelectedStream"));
    auto* rate = status->findChild<QObject*>(QStringLiteral("correctionsDataRate"));
    QVERIFY(source && stream && rate);
    QCOMPARE(source->property("labelText").toString(), QStringLiteral("None"));
    QVERIFY(!rate->property("visible").toBool());

    const QString instance = QStringLiteral("ntrip://caster.example.com:2101/MOUNT");
    // A stream is listed once it delivers corrections.
    auto ntrip = corrections.openSource(GPSCorrectionSettings::Ntrip, instance);
    const auto frame = GPSTest::rtcmMessage(1005, 20);
    QVERIFY(GPSTest::advanceTick(scheduler));
    ntrip->submit(frame, scheduler.nowMs());
    QVERIFY(GPSTest::advanceTick(scheduler));
    QCOMPARE(corrections.selectedStream().source, static_cast<int>(GPSCorrectionSettings::Ntrip));
    QCOMPARE(corrections.selectedBytesPerSecond(), quint64(frame.size()));
    QCOMPARE(source->property("labelText").toString(), GPSCorrectionManager::sourceName(static_cast<int>(GPSCorrectionSettings::Ntrip)));
    QVERIFY(stream->property("visible").toBool());
    QCOMPARE(stream->property("labelText").toString(), instance);
    QVERIFY(rate->property("visible").toBool());
    QCOMPARE(rate->property("labelText").toString(), QStringLiteral("%1/s").arg(QGC::bigSizeToString(frame.size())));

    ntrip.reset();
    QVERIFY(GPSTest::advanceTick(scheduler));
    QCOMPARE(corrections.state(), GPSCorrectionManager::State::Inactive);
    QCOMPARE(corrections.selectedBytesPerSecond(), 0ULL);
    QCOMPARE(source->property("labelText").toString(), QStringLiteral("None"));
}

void GPSCorrectionsPanelTest::_selectedMessageRates()
{
    using namespace std::chrono_literals;
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    GPSTest::QmlEngine engine;
    auto status =
        engine.create(GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Corrections/CorrectionsStatus.qml")), {{QStringLiteral("corrections"), QVariant::fromValue(&corrections)}});
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* types = status->findChild<QQuickItem*>(QStringLiteral("correctionsMessageTypes"));
    QVERIFY(types);
    QVERIFY(!types->isVisible());
    const auto chips = [types]() { return GPSTest::findItems(types, [](QQuickItem* item) { return item->objectName() == QStringLiteral("rtcmMessageLabel"); }); };
    const auto texts = [&chips]() {
        QStringList result;
        for (const auto* chip : chips()) {
            result.append(chip->property("text").toString());
        }
        return result;
    };

    const auto udp = corrections.openSource(GPSCorrectionSettings::Udp, QStringLiteral("peer"));
    const auto submit = [&](int id) { udp->submit(rtcmMessage(id), scheduler.nowMs()); };
    submit(1077);
    submit(1005);
    QVERIFY(GPSTest::advanceDiagnostics(scheduler));
    QVERIFY(types->isVisible());
    QCOMPARE(texts(), (QStringList{QStringLiteral(u"1005 \u00d7 1"), QStringLiteral(u"1077 \u00d7 1")}));
    const auto initial = chips();
    for (int i = 0; i < 10; ++i) {
        QVERIFY(GPSTest::advanceDiagnostics(scheduler));
        submit(1077);
        QVERIFY(GPSTest::advanceDiagnostics(scheduler));
    }
    submit(1005);
    QVERIFY(GPSTest::advanceDiagnostics(scheduler));
    QCOMPARE(chips(), initial);
    QCOMPARE(texts(), (QStringList{QStringLiteral(u"1005 \u00d7 2, every 2 s"), QStringLiteral(u"1077 \u00d7 11, 5 Hz")}));

    // A type can stop while the stream is still fresh.
    QVERIFY(scheduler.advanceBy(2s));
    QCOMPARE(texts(), (QStringList{QStringLiteral(u"1005 \u00d7 2, every 2 s"), QStringLiteral(u"1077 \u00d7 11")}));
    QVERIFY(scheduler.advanceBy(4s));
    QVERIFY(!types->isVisible());
    QVERIFY(chips().isEmpty());
}

void GPSCorrectionsPanelTest::_selectedBaseStation()
{
    using namespace std::chrono_literals;
    auto* units = SettingsManager::instance()->unitsSettings()->horizontalDistanceUnits();
    units->setRawValue(UnitsSettings::HorizontalDistanceUnitsMeters);
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    SettingsManager::instance()->unitsSettings()->verticalDistanceUnits()->setRawValue(UnitsSettings::VerticalDistanceUnitsMeters);
    QSignalSpy changes(&corrections, &GPSCorrectionManager::basePositionChanged);
    GPSTest::QmlEngine engine;
    auto status = engine.create(GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Corrections/CorrectionsStatus.qml")),
                                {{QStringLiteral("corrections"), QVariant::fromValue(&corrections)}, {QStringLiteral("gcsPosition"), QVariant::fromValue(QGeoCoordinate())}});
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* latitude = status->findChild<QQuickItem*>(QStringLiteral("correctionsBaseLatitude"));
    auto* longitude = status->findChild<QQuickItem*>(QStringLiteral("correctionsBaseLongitude"));
    auto* distance = status->findChild<QQuickItem*>(QStringLiteral("correctionsBaseDistance"));
    auto* stationId = status->findChild<QQuickItem*>(QStringLiteral("correctionsStationId"));
    auto* height = status->findChild<QQuickItem*>(QStringLiteral("correctionsAntennaHeight"));
    auto* ellipsoid = status->findChild<QQuickItem*>(QStringLiteral("correctionsBaseEllipsoidHeight"));
    auto* movement = status->findChild<QQuickItem*>(QStringLiteral("correctionsBasePositionWarning"));
    auto* age = status->findChild<QQuickItem*>(QStringLiteral("correctionsBaseAge"));
    QVERIFY(latitude && longitude && distance && stationId && height && ellipsoid && movement && age);
    QVERIFY(!ellipsoid->isVisible() && !movement->isVisible());
    QVERIFY(!stationId->isVisible() && !height->isVisible() && !age->isVisible());

    const auto ntrip = corrections.openSource(GPSCorrectionSettings::Ntrip, QStringLiteral("caster/MOUNT"));
    const auto observations = rtcmMessage(1077);
    ntrip->submit(observations, scheduler.nowMs());
    QVERIFY(GPSTest::advanceDiagnostics(scheduler));
    QVERIFY(!latitude->isVisible() && !longitude->isVisible() && !distance->isVisible());

    const auto frame = rtcmStation1005();
    const auto replacement = rtcmStation1006();
    ntrip->submit(frame, scheduler.nowMs());
    QVERIFY(GPSTest::advanceDiagnostics(scheduler));
    QVERIFY(latitude->isVisible() && longitude->isVisible());
    QVERIFY(stationId->isVisible() && age->isVisible() && !height->isVisible());
    QCOMPARE(stationId->property("labelText").toString(), QStringLiteral("0"));
    QCOMPARE(age->property("labelText").toString(), QStringLiteral("0 s"));
    QCOMPARE(latitude->property("labelText").toString(), QStringLiteral("32.0658325"));
    QCOMPARE(longitude->property("labelText").toString(), QStringLiteral("34.7738190"));
    QVERIFY(!distance->isVisible());
    const auto base = corrections.basePosition();
    QVERIFY(qAbs(base.altitude() - 72.1342) < 0.001);
    QVERIFY(ellipsoid->isVisible());
    QCOMPARE(ellipsoid->property("labelText").toString(), QString::number(base.altitude(), 'f', 4) + QStringLiteral(" m"));
    auto* vertical = SettingsManager::instance()->unitsSettings()->verticalDistanceUnits();
    vertical->setRawValue(UnitsSettings::VerticalDistanceUnitsFeet);
    QVERIFY(ellipsoid->property("labelText").toString().endsWith(QStringLiteral(" ft")));
    vertical->setRawValue(UnitsSettings::VerticalDistanceUnitsMeters);
    ntrip->submit(frame, scheduler.nowMs());
    ntrip->submit(replacement, scheduler.nowMs() - 1);
    QVERIFY(GPSTest::advanceDiagnostics(scheduler));
    QCOMPARE(changes.size(), 1);
    QCOMPARE(corrections.basePosition(), base);
    const auto gcs = base.atDistanceAndAzimuth(2500, 90);
    QVERIFY(status->setProperty("gcsPosition", QVariant::fromValue(gcs)));
    QVERIFY(distance->isVisible());
    QCOMPARE(distance->property("labelText").toString(), QStringLiteral("2500 m"));
    units->setRawValue(UnitsSettings::HorizontalDistanceUnitsFeet);
    QCOMPARE(distance->property("labelText").toString(), QStringLiteral("8202 ft"));
    units->setRawValue(UnitsSettings::HorizontalDistanceUnitsMeters);

    ntrip->submit(replacement, scheduler.nowMs());
    QVERIFY(GPSTest::advanceDiagnostics(scheduler));
    QCOMPARE(changes.size(), 2);
    QCOMPARE(stationId->property("labelText").toString(), QStringLiteral("4095 (was 0)"));
    QVERIFY(stationId->property("label").toString().contains(QStringLiteral("computed base")));
    QVERIFY(!movement->isVisible());
    QVERIFY(height->isVisible());
    QCOMPARE(height->property("labelText").toString(), QStringLiteral("3.2769 m"));
    QCOMPARE(latitude->property("labelText").toString(), QStringLiteral("-33.8688197"));
    QCOMPARE(longitude->property("labelText").toString(), QStringLiteral("151.2092955"));
    const int meters = qRound(gcs.distanceTo(QGeoCoordinate(-33.8688197, 151.2092955)));
    QCOMPARE(distance->property("labelText").toString(), QStringLiteral("%1 m").arg(meters));
    QVERIFY(status->setProperty("showCoordinates", false));
    QVERIFY(!ellipsoid->isVisible() && ellipsoid->property("labelText").toString().isEmpty());
    QVERIFY(!latitude->isVisible() && !longitude->isVisible() && distance->isVisible());

    const auto local = corrections.openSource(GPSCorrectionSettings::LocalReceiver, {});
    local->submit(observations, scheduler.nowMs());
    QVERIFY(scheduler.advanceBy(GPSCorrectionSelector::SWITCH_HOLD_DOWN));
    QVERIFY(distance->isVisible());
    local->submit(observations, scheduler.nowMs());
    QVERIFY(GPSTest::advanceDiagnostics(scheduler));
    QVERIFY(!distance->isVisible());
    QVERIFY(!stationId->isVisible() && !height->isVisible() && !age->isVisible());
    local->submit(rtcmEquatorStation(0, false, 12500), scheduler.nowMs());
    local->submit(rtcmEquatorStation(0), scheduler.nowMs());
    QVERIFY(GPSTest::advanceDiagnostics(scheduler));
    QCOMPARE(height->property("labelText").toString(), QStringLiteral("1.2500 m"));
    QVERIFY(!movement->isVisible());
    local->submit(rtcmEquatorStation(15000), scheduler.nowMs());
    QVERIFY(GPSTest::advanceDiagnostics(scheduler));
    QVERIFY(!height->isVisible() && movement->isVisible());
    QVERIFY(movement->property("text").toString().contains(QStringLiteral("1.5 m")));
    QVERIFY(distance->isVisible());
    QCOMPARE(stationId->property("labelText").toString(), QStringLiteral("0"));
    for (int second = 0; second < 61; ++second) {
        local->submit(rtcmMsmFrame(1077, 9), scheduler.nowMs());
        QVERIFY(advanceTick(scheduler));
    }
    QVERIFY(age->isVisible() && !distance->isVisible());
    QVERIFY(!movement->isVisible());
    QVERIFY(age->property("labelText").toString().startsWith(QStringLiteral("Stale")));
    QVERIFY(scheduler.advanceBy(GPSCorrectionSelector::FRESHNESS_TIMEOUT + 1s));
    QVERIFY(!stationId->isVisible() && !age->isVisible());
    QVERIFY(!distance->isVisible());
    QVERIFY(!corrections.basePosition().isValid());
}

void GPSCorrectionsPanelTest::_sameEndpointLosesBasePosition_data()
{
    QTest::addColumn<bool>("reconnect");
    QTest::newRow("reconnect") << true;
    QTest::newRow("expire-between-refreshes") << false;
}

void GPSCorrectionsPanelTest::_sameEndpointLosesBasePosition()
{
    using namespace std::chrono_literals;
    QFETCH(bool, reconnect);
    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    GPSTest::QmlEngine engine;
    auto status = engine.create(GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Corrections/CorrectionsStatus.qml")),
                                {{QStringLiteral("corrections"), QVariant::fromValue(&corrections)}, {QStringLiteral("gcsPosition"), QVariant::fromValue(QGeoCoordinate(32, 35))}});
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* distance = status->findChild<QQuickItem*>(QStringLiteral("correctionsBaseDistance"));
    QVERIFY(distance);
    const auto open = [&corrections]() { return corrections.openSource(GPSCorrectionSettings::Ntrip, QStringLiteral("caster/MOUNT")); };
    auto source = open();
    // Offset the last receipt so its expiry falls between the periodic one-second refreshes.
    QVERIFY(scheduler.advanceBy(250ms));
    source->submit(rtcmStation1005(), scheduler.nowMs());
    QVERIFY(GPSTest::advanceDiagnostics(scheduler));
    QVERIFY(distance->isVisible());
    if (reconnect) {
        source.reset();
        source = open();
    } else {
        QVERIFY(scheduler.advanceBy(GPSCorrectionSelector::FRESHNESS_TIMEOUT - 100ms));
        QVERIFY(distance->isVisible());
    }
    source->submit(rtcmMessage(1077), scheduler.nowMs());
    QVERIFY(GPSTest::advanceDiagnostics(scheduler));
    QCOMPARE(corrections.state(), GPSCorrectionManager::State::Fresh);
    QVERIFY(!corrections.basePosition().isValid());
    QVERIFY(!distance->isVisible());
}

void GPSCorrectionsPanelTest::_ntripErrorActionRetries()
{
    const auto fail = [this](MockNTRIPTransport* transport) {
        expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("NTRIP error:.*Connection failed")));
        transport->simulateError(NTRIPError::AuthFailed, QStringLiteral("Connection failed"));
        deliverQueuedCalls();
        verifyExpectedLogMessage();
    };
    ScriptedNTRIP ntrip;
    // The manager deletes a failed transport when it retries.
    QPointer<MockNTRIPTransport> first = ntrip.nextTransport();
    ntrip.manager.init();
    fail(first);
    QCOMPARE(ntrip.manager.connectionStatus(), NTRIPManager::ConnectionStatus::Error);
    QPointer<MockNTRIPTransport> retry = ntrip.nextTransport();

    GPSTest::QmlWindowFixture window(640, 400);
    GPSTest::QmlEngine engine;
    Fact enabled(0, QStringLiteral("enabled"), FactMetaData::valueTypeBool);
    enabled.setRawValue(true);
    std::unique_ptr<QObject> panel = createConnectionPanel(engine, window, ntrip.manager, enabled);
    QVERIFY2(panel, qPrintable(engine.lastError()));
    QVERIFY(window.show());
    auto* button = panel->findChild<QObject*>(QStringLiteral("ntripConnectButton"));
    auto* disconnect = panel->findChild<QObject*>(QStringLiteral("ntripDisconnectButton"));
    QVERIFY(button);
    QVERIFY(disconnect);
    QCOMPARE(button->property("text").toString(), QStringLiteral("Retry"));
    QTRY_VERIFY_WITH_TIMEOUT(disconnect->property("visible").toBool(), TestTimeout::shortMs());
    QVERIFY(QMetaObject::invokeMethod(button, "click"));
    QVERIFY(retry);
    QCOMPARE(retry->startCount, 1);
    // Retrying starts a new transport; the failed one is never restarted.
    QVERIFY(!first || first->startCount == 1);
    QCOMPARE(ntrip.manager.connectionStatus(), NTRIPManager::ConnectionStatus::Connecting);
    QVERIFY(enabled.rawValue().toBool());
    QVERIFY(button->property("enabled").toBool());
    QCOMPARE(button->property("text").toString(), QStringLiteral("Cancel connection"));
    QTRY_VERIFY_WITH_TIMEOUT(!disconnect->property("visible").toBool(), TestTimeout::shortMs());
    fail(retry);
    QCOMPARE(ntrip.manager.connectionStatus(), NTRIPManager::ConnectionStatus::Error);
    QTRY_VERIFY_WITH_TIMEOUT(disconnect->property("visible").toBool(), TestTimeout::shortMs());
    QVERIFY(QMetaObject::invokeMethod(disconnect, "click"));
    QVERIFY(!enabled.rawValue().toBool());
    QCOMPARE(retry->startCount, 1);
}

void GPSCorrectionsPanelTest::_cancelPendingHandshake()
{
    auto* settings = SettingsManager::instance()->ntripSettings();
    auto* enabled = settings->ntripServerConnectEnabled();
    settings->ntripServerHostAddress()->setRawValue(QStringLiteral("caster.example.com"));
    settings->ntripMountpoint()->setRawValue(QStringLiteral("TEST"));
    settings->ntripRequireVehicle()->setRawValue(false);
    enabled->setRawValue(true);
    ScriptedNTRIP ntrip;
    GPSSettingsBindings::bindNtrip(settings, &ntrip.manager);
    auto* transport = ntrip.nextTransport();
    ntrip.manager.init();
    GPSTest::QmlWindowFixture window(640, 400);
    GPSTest::QmlEngine engine;
    const auto panel = createConnectionPanel(engine, window, ntrip.manager, *enabled);
    QVERIFY2(panel, qPrintable(engine.lastError()));
    QVERIFY(window.show());
    auto* button = panel->findChild<QQuickItem*>(QStringLiteral("ntripConnectButton"));
    QVERIFY(button && button->isEnabled());
    QCOMPARE(button->property("text").toString(), QStringLiteral("Cancel connection"));

    // A pending enable from Retry and a queued error must both be ignored after cancellation.
    emit ntrip.manager.enableRequested();
    transport->simulateError(NTRIPError::SocketError, QStringLiteral("cancelled"));
    QVERIFY(QMetaObject::invokeMethod(button, "click"));
    QCOMPARE(ntrip.manager.connectionStatus(), NTRIPManager::ConnectionStatus::Disconnected);
    QCOMPARE(transport->stopCount, 1);
    transport->simulateConnect();
    QVERIFY(transport->sentNmea.isEmpty());
    deliverQueuedCalls();
    QVERIFY(!enabled->rawValue().toBool());
    QVERIFY(ntrip.scheduler.advanceBy(std::chrono::seconds(30)));
    QCOMPARE(ntrip.manager.connectionStatus(), NTRIPManager::ConnectionStatus::Disconnected);
    QCOMPARE(button->property("text").toString(), QStringLiteral("Connect"));
}

void GPSCorrectionsPanelTest::_ntripFilterWarning()
{
    ScriptedNTRIP ntrip;
    auto config = ntrip.manager.configuration();
    config.filter.whitelist = QStringLiteral("1005,invalid");
    ntrip.manager.setConfiguration(config);
    auto* transport = ntrip.nextTransport(true);
    ntrip.manager.init();
    GPSTest::QmlWindowFixture window(640, 400);
    GPSTest::QmlEngine engine;
    Fact enabled(0, QStringLiteral("enabled"), FactMetaData::valueTypeBool);
    enabled.setRawValue(true);
    std::unique_ptr<QObject> panel = createConnectionPanel(engine, window, ntrip.manager, enabled);
    QVERIFY2(panel, qPrintable(engine.lastError()));
    QVERIFY(window.show());
    auto* warning = panel->findChild<QQuickItem*>(QStringLiteral("ntripMessageFilterError"));
    QVERIFY(warning);
    QTRY_VERIFY_WITH_TIMEOUT(warning->isVisible(), TestTimeout::shortMs());
    QVERIFY(warning->property("text").toString().contains(QStringLiteral("4095")));

    config.filter.whitelist = QStringLiteral("1005");
    ntrip.manager.setConfiguration(config);
    QVERIFY(!warning->isVisible());
    transport->simulateRtcmData(rtcmMessage(1077), ntrip.scheduler.nowMs());
    deliverQueuedCalls();
    QVERIFY(ntrip.scheduler.advanceBy(std::chrono::seconds(1)));
    QVERIFY(warning->isVisible());
    QVERIFY(warning->property("text").toString().contains(QStringLiteral("1077")));
    transport->simulateRtcmData(rtcmMessage(1005), ntrip.scheduler.nowMs());
    deliverQueuedCalls();
    QVERIFY(ntrip.scheduler.advanceBy(std::chrono::seconds(1)));
    QVERIFY(!warning->isVisible());
}

void GPSCorrectionsPanelTest::_ntripConnectionActionIsIdempotent_data()
{
    QTest::addColumn<int>("status");
    QTest::addColumn<bool>("enabledBefore");
    QTest::addColumn<bool>("enabledAfter");
    QTest::newRow("disconnect") << static_cast<int>(NTRIPManager::ConnectionStatus::Connected) << true << false;
    QTest::newRow("cancel-reconnect") << static_cast<int>(NTRIPManager::ConnectionStatus::Reconnecting) << true << false;
    QTest::newRow("connect") << static_cast<int>(NTRIPManager::ConnectionStatus::Disconnected) << false << true;
}

void GPSCorrectionsPanelTest::_ntripConnectionActionIsIdempotent()
{
    QFETCH(int, status);
    QFETCH(bool, enabledBefore);
    QFETCH(bool, enabledAfter);
    ScriptedNTRIP ntrip;
    if (status != static_cast<int>(NTRIPManager::ConnectionStatus::Disconnected)) {
        MockNTRIPTransport* transport = ntrip.nextTransport(true);
        ntrip.manager.init();
        if (status == static_cast<int>(NTRIPManager::ConnectionStatus::Reconnecting)) {
            expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("NTRIP error:.*caster closed")));
            transport->simulateError(NTRIPError::ServerDisconnected, QStringLiteral("caster closed"));
            deliverQueuedCalls();
            verifyExpectedLogMessage();
        }
    }
    QCOMPARE(static_cast<int>(ntrip.manager.connectionStatus()), status);
    // A click that started a connection attempt would open this transport.
    QPointer<MockNTRIPTransport> unexpected = ntrip.nextTransport();
    GPSTest::QmlWindowFixture window(640, 400);
    GPSTest::QmlEngine engine;
    Fact enabled(0, QStringLiteral("enabled"), FactMetaData::valueTypeBool);
    enabled.setRawValue(enabledBefore);
    SettingsManager::instance()->ntripSettings()->ntripServerHostAddress()->setRawValue(QStringLiteral("caster.example.com"));
    std::unique_ptr<QObject> panel = createConnectionPanel(engine, window, ntrip.manager, enabled);
    QVERIFY2(panel, qPrintable(engine.lastError()));
    auto* button = panel->findChild<QObject*>(QStringLiteral("ntripConnectButton"));
    QVERIFY(button);
    QVERIFY(button->property("enabled").toBool());
    // The manager applies the setting after a debounce, so its status still reflects the first click.
    for (int click = 0; click < 2; ++click) {
        QVERIFY(QMetaObject::invokeMethod(button, "click"));
        QCOMPARE(enabled.rawValue().toBool(), enabledAfter);
    }
    QCOMPARE(static_cast<int>(ntrip.manager.connectionStatus()), status);
    QVERIFY(unexpected);
    QCOMPARE(unexpected->startCount, 0);
}

void GPSCorrectionsPanelTest::_ntripMountpointLockedWhileActive()
{
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> panel = engine.create(QUrl(QStringLiteral("qrc:/qml/QGroundControl/GPS/NTRIP/NTRIPMountpointBrowser.qml")), {{QStringLiteral("_isActive"), true}});
    QVERIFY2(panel, qPrintable(engine.lastError()));
    auto* list = panel->findChild<QObject*>(QStringLiteral("ntripMountpointList"));
    QVERIFY(list);
    QVERIFY(!list->property("enabled").toBool());
    QVERIFY(panel->setProperty("_isActive", false));
    QVERIFY(list->property("enabled").toBool());
}

void GPSCorrectionsPanelTest::_ntripLongStatusWrapsWithinPanel()
{
    const auto fail = [this](MockNTRIPTransport* transport, const QString& detail) {
        expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("NTRIP error:")));
        transport->simulateError(NTRIPError::AuthFailed, detail);
        deliverQueuedCalls();
        verifyExpectedLogMessage();
    };
    ScriptedNTRIP ntrip;
    MockNTRIPTransport* first = ntrip.nextTransport();
    ntrip.manager.init();
    fail(first, QStringLiteral("Connection failed"));
    QCOMPARE(ntrip.manager.connectionStatus(), NTRIPManager::ConnectionStatus::Error);
    GPSTest::QmlWindowFixture window(640, 400);
    GPSTest::QmlEngine engine;
    Fact enabled(0, QStringLiteral("enabled"), FactMetaData::valueTypeBool);
    enabled.setRawValue(true);
    std::unique_ptr<QObject> panel = createConnectionPanel(engine, window, ntrip.manager, enabled);
    QVERIFY2(panel, qPrintable(engine.lastError()));
    auto* panelItem = qobject_cast<QQuickItem*>(panel.get());
    QVERIFY(panelItem);
    panelItem->setWidth(480);
    QVERIFY(window.show());
    const qreal shortWidth = panelItem->implicitWidth();

    const QString longMessage = QStringLiteral("certificate rejected ").repeated(20);
    MockNTRIPTransport* retry = ntrip.nextTransport();
    ntrip.manager.retryNTRIP();
    fail(retry, longMessage);
    QCOMPARE(ntrip.manager.connectionStatus(), NTRIPManager::ConnectionStatus::Error);
    QCOMPARE(ntrip.manager.statusMessage(), longMessage);
    const auto statusLabel = [&]() -> QQuickItem* {
        const auto labels =
            GPSTest::findItems(panelItem, [&](QQuickItem* item) { return item->property("text").toString() == longMessage && item->property("lineCount").isValid(); });
        return labels.isEmpty() ? nullptr : labels.first();
    };
    QTRY_VERIFY_WITH_TIMEOUT(statusLabel(), TestTimeout::mediumMs());
    QVERIFY(window.waitForPolish());
    // The message wraps inside the panel instead of widening every settings group on the page.
    QCOMPARE(panelItem->implicitWidth(), shortWidth);
    QVERIFY(statusLabel()->property("lineCount").toInt() > 1);
    const auto buttons = GPSTest::findItems(panelItem, [](QQuickItem* item) { return item->objectName() == QLatin1String("ntripConnectButton"); });
    QCOMPARE(buttons.size(), 1);
    const QPointF buttonRight = buttons.first()->mapToItem(panelItem, QPointF(buttons.first()->width(), 0));
    QVERIFY2(buttonRight.x() <= panelItem->width(), qPrintable(QString::number(buttonRight.x())));
}

void GPSCorrectionsPanelTest::_ntripMountpointIsTheStreamsOwn()
{
    using Status = NTRIPManager::ConnectionStatus;
    ScriptedNTRIP ntrip;
    NTRIPManager::Configuration configuration = ntrip.manager.configuration();
    NTRIPManager::SavedCaster backup;
    backup.name = QStringLiteral("Backup");
    backup.connection = configuration.connection;
    backup.connection.host = QStringLiteral("backup.example.com");
    backup.connection.mountpoint = QStringLiteral("BACKUP");
    configuration.failover = true;
    configuration.savedCasters = {backup};
    ntrip.manager.setConfiguration(configuration);
    NTRIPAttempts attempts(ntrip.manager, true);
    ntrip.manager.init();
    QCOMPARE(ntrip.manager.connectionStatus(), Status::Connected);

    GPSTest::QmlWindowFixture window(640, 400);
    GPSTest::QmlEngine engine;
    Fact enabled(0, QStringLiteral("enabled"), FactMetaData::valueTypeBool);
    enabled.setRawValue(true);
    const std::unique_ptr<QObject> panel = createConnectionPanel(engine, window, ntrip.manager, enabled);
    QVERIFY2(panel, qPrintable(engine.lastError()));
    QVERIFY(window.show());
    const auto* const row = panel->findChild<QQuickItem*>(QStringLiteral("ntripMountpoint"));
    QVERIFY(row);
    // The row names the mountpoint of the stream the panel's connection receives.
    QVERIFY(row->isVisible());
    QCOMPARE(row->property("labelText").toString(), configuration.connection.mountpoint);

    // Failover goes on to a saved caster, whose mountpoint is another: the row follows the status beside it.
    QVERIFY(_failAttempts(ntrip.manager, ntrip.scheduler, attempts, 3));
    QCOMPARE(ntrip.manager.connectionStatus(), Status::Connected);
    QVERIFY(ntrip.manager.statusMessage().endsWith(QStringLiteral("(saved caster Backup)")));
    QVERIFY(!GPSTest::findItems(qobject_cast<QQuickItem*>(panel.get()), [&](QQuickItem* item) {
                 return item->isVisible() && item->property("text").toString() == ntrip.manager.statusMessage();
             }).isEmpty());
    QVERIFY(row->isVisible());
    QCOMPARE(row->property("labelText").toString(), backup.connection.mountpoint);
    ntrip.manager.shutdown();
}

void GPSCorrectionsPanelTest::_ntripHidesStreamShownInCorrections_data()
{
    QTest::addColumn<int>("source");
    QTest::addColumn<QString>("filter");
    QTest::addColumn<bool>("shown");
    QTest::newRow("ntrip-selected") << static_cast<int>(GPSCorrectionSettings::Ntrip) << QString() << false;
    // The corrections panel counts what the filter lets through, and this one what the caster sends.
    QTest::newRow("filtered") << static_cast<int>(GPSCorrectionSettings::Ntrip) << QStringLiteral("1005") << true;
    QTest::newRow("other-source-selected") << static_cast<int>(GPSCorrectionSettings::Udp) << QString() << true;
}

void GPSCorrectionsPanelTest::_ntripHidesStreamShownInCorrections()
{
    QFETCH(int, source);
    QFETCH(QString, filter);
    QFETCH(bool, shown);
    SettingsManager::instance()->ntripSettings()->ntripWhitelist()->setRawValue(filter);
    ScriptedNTRIP ntrip;
    auto* transport = ntrip.nextTransport(true);
    ntrip.manager.init();
    transport->simulateRtcmData(rtcmMessage(1005), ntrip.scheduler.nowMs());
    deliverQueuedCalls();
    QVERIFY(ntrip.scheduler.advanceBy(std::chrono::seconds(1)));

    ManualScheduler scheduler;
    GPSCorrectionManager corrections(nullptr, &scheduler);
    GPSTest::QmlWindowFixture window(640, 400);
    GPSTest::QmlEngine engine;
    Fact enabled(0, QStringLiteral("enabled"), FactMetaData::valueTypeBool);
    enabled.setRawValue(true);
    const auto panel = createConnectionPanel(engine, window, ntrip.manager, enabled);
    QVERIFY2(panel, qPrintable(engine.lastError()));
    QVERIFY(panel->setProperty("corrections", QVariant::fromValue(&corrections)));
    QVERIFY(window.show());
    auto* mountpoint = panel->findChild<QQuickItem*>(QStringLiteral("ntripMountpoint"));
    auto* types = panel->findChild<QQuickItem*>(QStringLiteral("ntripMessageTypes"));
    auto* received = panel->findChild<QQuickItem*>(QStringLiteral("ntripDataReceived"));
    QVERIFY(mountpoint && types && received);
    const auto rateShown = [received] { return received->property("labelText").toString().contains(QStringLiteral("/s")); };
    // No stream is selected yet, so only this panel can show it.
    QVERIFY(mountpoint->isVisible() && types->isVisible() && rateShown());

    const auto stream = corrections.openSource(static_cast<GPSCorrectionSettings::CorrectionSource>(source), QStringLiteral("stream"));
    stream->submit(rtcmMessage(1005), scheduler.nowMs());
    QVERIFY(GPSTest::advanceTick(scheduler));
    QCOMPARE(corrections.state(), GPSCorrectionManager::State::Fresh);
    QCOMPARE(mountpoint->isVisible(), shown);
    QCOMPARE(types->isVisible(), shown);
    QCOMPARE(rateShown(), shown);
    // The total counts towards the user's data plan, so it always stays.
    QVERIFY(received->isVisible());
}

void GPSCorrectionsPanelTest::_ntripMountpointButtonsAligned()
{
    NTRIPSourceTableModel model;
    model.parseSourceTable(QStringLiteral(
        "STR;LONG;Long;RTCM 3.3;1005(1),1077(1);2;GPS+GLO+GAL+BDS+SBAS+QZSS;NET;FRA;0;0;0;0;gen;none;B;N;15200;\r\n"
        "STR;S;Short;RTCM 3.3;1005(1);2;GPS;NET;FRA;0;0;0;0;gen;none;N;N;0;\r\n"
        "ENDSOURCETABLE\r\n"));
    QCOMPARE(model.rowCount(), 2);
    GPSTest::QmlWindowFixture window(640, 400);
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> list = engine.create(
        QUrl(QStringLiteral("qrc:/qml/QGroundControl/GPS/NTRIP/NTRIPMountpointList.qml")),
        {{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())},
         {QStringLiteral("width"), 480},
         {QStringLiteral("height"), 300},
         {QStringLiteral("model"), QVariant::fromValue(&model)}});
    QVERIFY2(list, qPrintable(engine.lastError()));
    auto* listItem = qobject_cast<QQuickItem*>(list.get());
    QVERIFY(listItem);
    QVERIFY(window.show());
    const auto buttons = [&]() {
        return GPSTest::findItems(listItem, [](QQuickItem* item) { return item->inherits("QQuickAbstractButton") && item->isVisible() && item->width() > 0; });
    };
    QTRY_COMPARE_WITH_TIMEOUT(buttons().size(), 2, TestTimeout::mediumMs());
    const auto right = [listItem](QQuickItem* button) { return button->mapToItem(listItem, QPointF(button->width(), 0)).x(); };
    QTRY_COMPARE_WITH_TIMEOUT(right(buttons().at(0)), right(buttons().at(1)), TestTimeout::mediumMs());
}

void GPSCorrectionsPanelTest::_correctionsStatusShowsStreamContent()
{
    using namespace std::chrono_literals;
    GPSTest::CorrectionFixture fixture;
    auto& corrections = fixture.corrections;
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> status =
        engine.create(GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Corrections/CorrectionsStatus.qml")), {{QStringLiteral("corrections"), QVariant::fromValue(&corrections)}});
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* content = status->findChild<QObject*>(QStringLiteral("correctionsStreamContent"));
    auto* warning = status->findChild<QObject*>(QStringLiteral("correctionsStreamWarning"));
    QVERIFY(content && warning);
    QVERIFY(!content->property("visible").toBool());
    QVERIFY(!warning->property("visible").toBool());

    // The constellations of the stream's observations, with the satellites of each.
    const QList<GPSTest::CorrectionFixture::Observation> observations{{1137, 1}, {1107, 2}, {1117, 3}, {1127, 4}, {1097, 7}, {1087, 6}, {1077, 9}};
    const auto window = std::chrono::duration_cast<std::chrono::seconds>(RTCMStreamContent::WINDOW);
    QVERIFY(fixture.streamFor(1s, observations));
    QVERIFY(content->property("visible").toBool());
    QCOMPARE(content->property("label").toString(), QStringLiteral("Constellations"));
    QCOMPARE(content->property("labelText").toString(), QStringLiteral(u"GPS\u00a09, GLONASS\u00a06, Galileo\u00a07, BeiDou\u00a04, QZSS\u00a03, SBAS\u00a02, NavIC\u00a01"));
    QVERIFY(!warning->property("visible").toBool());

    auto* capacity = status->findChild<QObject*>(QStringLiteral("correctionsLinkCapacityWarning"));
    QVERIFY(capacity && !capacity->property("visible").toBool());
    fixture.links.first().load.baud = 1200;

    // A stream that never tells where its base station is gets a warning.
    QVERIFY(fixture.streamFor(window, observations));
    QVERIFY(warning->property("visible").toBool());
    QCOMPARE(warning->property("text").toString(), corrections.streamWarning());
    QVERIFY(warning->property("text").toString().contains(QStringLiteral("1005 or 1006")));
    QVERIFY(capacity->property("visible").toBool());
    QCOMPARE(capacity->property("text").toString(), corrections.linkCapacityWarning());
    QVERIFY(warning->property("warning").toBool());

    QVERIFY(fixture.streamFor(window, {}, {GPSTest::rtcmStation1005()}));
    QVERIFY(!content->property("visible").toBool());
    QVERIFY(warning->property("text").toString().contains(QStringLiteral("no satellite observations")));

    QVERIFY(fixture.streamFor(1s, {}, {rtcmLegacyObservation(1004, 12), rtcmLegacyObservation(1012, 5)}));
    QCOMPARE(content->property("labelText").toString(), QStringLiteral(u"GPS\u00a012, GLONASS\u00a05"));

    // Nothing is said of a stream that is no longer selected.
    QVERIFY(fixture.scheduler.advanceBy(GPSCorrectionSelector::FRESHNESS_TIMEOUT + 1s));
    QVERIFY(!content->property("visible").toBool());
    QVERIFY(!warning->property("visible").toBool());
}

void GPSCorrectionsPanelTest::_correctionsStatusShowsCaster()
{
    GPSCorrectionManager corrections;
    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> status = engine.create(
        GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Corrections/CorrectionsStatus.qml")),
        {{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())},
         {QStringLiteral("corrections"), QVariant::fromValue(&corrections)},
         {QStringLiteral("showWhenInactive"), false}});
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* clients = status->findChild<QObject*>(QStringLiteral("correctionsCasterClients"));
    auto* error = status->findChild<QObject*>(QStringLiteral("correctionsCasterError"));
    QVERIFY(clients && error);
    QVERIFY(!status->property("visible").toBool());

    // A caster that cannot start is shown even without a correction source.
    corrections.setConfiguration({.udpInput = {}, .udpOutput = {}, .caster = {.enabled = true}});
    QVERIFY(status->property("visible").toBool());
    QVERIFY(error->property("visible").toBool());
    QCOMPARE(error->property("text").toString(), corrections.casterError());
    QVERIFY(!clients->property("visible").toBool());

    corrections.setConfiguration({.udpInput = {}, .udpOutput = {}, .caster = {.enabled = true, .password = QStringLiteral("secret")}});
    QVERIFY(corrections.casterListening());
    const auto source = corrections.openSource(GPSCorrectionSettings::LocalReceiver, {});
    QTRY_VERIFY_WITH_TIMEOUT(clients->property("visible").toBool(), TestTimeout::mediumMs());
    QCOMPARE(clients->property("labelText").toString(), QStringLiteral("0"));
    QVERIFY(!error->property("visible").toBool());
}

UT_REGISTER_TEST(GPSCorrectionsPanelTest)
