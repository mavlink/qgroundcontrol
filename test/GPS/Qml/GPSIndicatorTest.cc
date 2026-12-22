#include "GPSIndicatorTest.h"

#include <chrono>
#include <initializer_list>
#include <memory>
#include <tuple>

#include <QtGui/QColor>
#include <QtPositioning/QGeoCoordinate>
#include <QtQuick/QQuickItem>

#include "Corrections/Support/CorrectionFixture.h"
#include "Fact.h"
#include "Fixtures/RAIIFixtures.h"
#include "GPSCorrectionManager.h"
#include "GPSManager.h"
#include "GPSReceiver.h"
#include "GPSReceiverFactGroup.h"
#include "MAVLinkLib.h"
#include "ManualScheduler.h"
#include "NTRIPSettings.h"
#include "Protocols/Support/ProtocolTestPackets.h"
#include "QGCPalette.h"
#include "Qml/Support/GPSPanelFixtures.h"
#include "RTCM/Support/RTCMTestFrames.h"
#include "RTKSettings.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"
#include "Receiver/Support/ScriptedReceiverWorker.h"
#include "SettingsManager.h"
#include "Support/GPSQmlTestHelpers.h"
#include "Support/GPSTestHelpers.h"
#include "UnitsSettings.h"
#include "Vehicle.h"
#include "VehicleGPSFactGroup.h"

using namespace GPSTest;

namespace {

/// The toolbar indicator in @a window without a vehicle, with @a inputs replacing the application state it shows; null
/// on failure, with the reason in the engine's lastError().
std::unique_ptr<QObject> createIndicator(GPSTest::QmlEngine& engine, const GPSTest::QmlWindowFixture& window, QVariantMap inputs = {})
{
    inputs.insert(QStringLiteral("parent"), QVariant::fromValue(window.contentItem()));
    inputs.insert(QStringLiteral("_activeVehicle"), QVariant::fromValue(static_cast<QObject*>(nullptr)));
    return engine.create(GPSTest::sourceQmlUrl(QStringLiteral("Toolbar/GPSIndicator.qml")), inputs);
}

/// The indicator's drawer page in @a window for @a vehicle, laid out for a 640 pixel drawer unless @a inputs give an
/// availableWidth; null on failure, with the reason in the engine's lastError().
std::unique_ptr<QObject> createIndicatorPage(GPSTest::QmlEngine& engine, const GPSTest::QmlWindowFixture& window, Vehicle* vehicle, QVariantMap inputs = {})
{
    inputs.insert(QStringLiteral("parent"), QVariant::fromValue(window.contentItem()));
    inputs.insert(QStringLiteral("activeVehicle"), QVariant::fromValue(vehicle));
    if (!inputs.contains(QStringLiteral("availableWidth"))) {
        inputs.insert(QStringLiteral("availableWidth"), 640);
    }
    return engine.create(GPSTest::sourceQmlUrl(QStringLiteral("Toolbar/GPSIndicatorPage.qml")), inputs);
}

QColor colorOf(const QObject* item)
{
    return item->property("color").value<QColor>();
}

void reportRtkFix(Vehicle& vehicle)
{
    auto* gps = vehicle.gpsFactGroup();
    gps->setLiveUpdates(true);
    gps->handleMessage(&vehicle, gpsRawMessage({.fixType = GPS_FIX_TYPE_RTK_FIXED, .satellitesVisible = 12}));
    gps->hdop()->setRawValue(0.9);
}

}  // namespace

void GPSIndicatorTest::_pagePanelUsesApplicationReceiver()
{
    // GPSReceiverSettingsTest covers the panel; the drawer shows it for the application's receiver and settings.
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::quectel));
    GPSReceiver* const receiver = GPSManager::instance()->receiver();
    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> page = createIndicatorPage(engine, window, nullptr, {{QStringLiteral("expanded"), true}});
    QVERIFY2(page, qPrintable(engine.lastError()));
    auto* consent = page->findChild<QObject*>(QStringLiteral("rtkPersistentChangesCheckBox"));
    QVERIFY(consent);
    if (!consent->property("visible").toBool()) {
        QSKIP("Persistent receiver settings require serial support");
    }
    QVERIFY(!consent->property("checked").toBool());
    QVERIFY(QMetaObject::invokeMethod(consent, "click"));
    QVERIFY(receiver->persistentChangesAllowed());
    receiver->setPersistentChangesAllowed(false);
    QVERIFY(!consent->property("checked").toBool());
}

void GPSIndicatorTest::_pageFitsWidth_data()
{
    QTest::addColumn<int>("width");
    QTest::newRow("mobile") << 320;
    QTest::newRow("narrow-desktop") << 640;
    QTest::newRow("desktop") << 1200;
}

void GPSIndicatorTest::_pageFitsWidth()
{
    QFETCH(int, width);
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::quectel));
    QVERIFY(!GPSManager::instance()->receiver()->hasReceiver());
    AppReceiver base;
    GPSReceiverFactGroup* const facts = base.facts();

    GPSTest::QmlWindowFixture window(width, 800);
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> page = createIndicatorPage(engine, window, nullptr, {{QStringLiteral("availableWidth"), width}});
    QVERIFY2(page, qPrintable(engine.lastError()));
    auto* item = qobject_cast<QQuickItem*>(page.get());
    QVERIFY(item);
    QVERIFY(window.show());
    QVERIFY(!page->property("expanded").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(item->height() > 0 && item->implicitHeight() > 0, TestTimeout::shortMs());
    QVERIFY(item->width() <= width + 1);

    auto* status = page->findChild<QQuickItem*>(QStringLiteral("rtkReceiverStatus"));
    auto* satellites = page->findChild<QQuickItem*>(QStringLiteral("rtkSatellitesInView"));
    auto* usage = page->findChild<QQuickItem*>(QStringLiteral("rtkSatellitesUsed"));
    QVERIFY(status && satellites && usage);
    QVERIFY(status->isVisible());
    const QString disconnectedText = status->property("text").toString();
    QVERIFY(!disconnectedText.isEmpty());
    QVERIFY(!satellites->isVisible());
    QVERIFY(!usage->isVisible());
    QVERIFY(status->mapRectToItem(item, status->boundingRect()).right() <= width + 1);

    QVERIFY(base.connect());
    settings.saved.setFactValue(facts->numSatellites(), 12);
    settings.saved.setFactValue(facts->numSatellitesUsed(), 7);
    facts->numSatellites()->sendDeferredValueChangedSignal();
    facts->numSatellitesUsed()->sendDeferredValueChangedSignal();
    QVERIFY(satellites->isVisible() && usage->isVisible());
    QVERIFY(status->property("text").toString() != disconnectedText);
    base.disconnect();
    // Values left from the receiver are hidden while it is disconnected.
    facts->numSatellites()->setRawValue(12);
    facts->numSatellitesUsed()->setRawValue(7);
    QVERIFY(status->isVisible() && !satellites->isVisible() && !usage->isVisible());
    QCOMPARE(status->property("text").toString(), disconnectedText);
    QVERIFY(item->height() > 0);

    // Expanded, the page shows the receiver settings within its width.
    QVERIFY(page->setProperty("expanded", true));
    QTRY_VERIFY_WITH_TIMEOUT(page->findChild<QQuickItem*>(QStringLiteral("gpsReceiverSettings")), TestTimeout::shortMs());
    auto* panel = page->findChild<QQuickItem*>(QStringLiteral("gpsReceiverSettings"));
    auto* connect = page->findChild<QQuickItem*>(QStringLiteral("rtkConnectButton"));
    QVERIFY(connect);
    // TCP connections are available even without serial support.
    QVERIFY(connect->isVisible());
    QVERIFY(connect->isEnabled());
    QTRY_VERIFY_WITH_TIMEOUT(panel->width() > 0, TestTimeout::mediumMs());
    // Once laid out, the panel has the width the page reserves for it, not the much smaller width its wrapped notes
    // report.
    QVERIFY(window.waitForPolish());
    QVERIFY2(qAbs(panel->width() - page->property("_settingsWidth").toReal()) <= 1, qPrintable(QStringLiteral("panel width %1").arg(panel->width())));
    QTRY_VERIFY_WITH_TIMEOUT(item->width() <= width + 1, TestTimeout::mediumMs());
    QVERIFY(panel->mapRectToItem(item, panel->boundingRect()).right() <= width + 1);

    // The toolbar keeps a saved location private until the operator asks to see it.
    settings.settings->useFixedBasePosition()->setRawValue(static_cast<int>(BaseModeDefinition::Mode::BaseFixed));
    QVERIFY(settings.settings->saveBaseSite({.name = QStringLiteral("North"), .latitude = 47.5, .longitude = 8.25}));
    auto* reveal = panel->findChild<QQuickItem*>(QStringLiteral("rtkShowSitePosition"));
    auto* preview = panel->findChild<QQuickItem*>(QStringLiteral("rtkBaseSitePreview"));
    QVERIFY(reveal && preview);
    QVERIFY(reveal->isVisible() && !preview->isVisible());
    QVERIFY(preview->property("text").toString().isEmpty());
    QVERIFY(QMetaObject::invokeMethod(reveal, "click"));
    QVERIFY(preview->isVisible());
    QVERIFY(preview->property("text").toString().contains(QStringLiteral("47.500000000")));
    QVERIFY(window.waitForPolish());
    QVERIFY(preview->mapRectToItem(item, preview->boundingRect()).right() <= width + 1);
}

void GPSIndicatorTest::_pageCorrectionsFitWidth_data()
{
    _pageFitsWidth_data();
}

void GPSIndicatorTest::_pageCorrectionsFitWidth()
{
    QFETCH(int, width);
    CorrectionFixture fixture;
    auto& corrections = fixture.corrections;
    QVERIFY(fixture.streamFor(std::chrono::seconds(1), {{1077, 12}, {1087, 12}, {1097, 12}, {1127, 12}, {1117, 12}, {1107, 12}, {1137, 12}}, {rtcmStation1005()}));
    QVERIFY(corrections.basePosition().isValid());

    GPSTest::QmlWindowFixture window(width, 800);
    GPSTest::QmlEngine engine;
    auto page = createIndicatorPage(engine, window, nullptr, {{QStringLiteral("availableWidth"), width}});
    QVERIFY2(page, qPrintable(engine.lastError()));
    auto* status = page->findChild<QQuickItem*>(QStringLiteral("gpsIndicatorCorrections"));
    QVERIFY(status);
    QVERIFY(status->setProperty("corrections", QVariant::fromValue(&corrections)));
    QVERIFY(status->setProperty("gcsPosition", QVariant::fromValue(corrections.basePosition().atDistanceAndAzimuth(7000000, 90))));
    auto* chips = status->findChild<QQuickItem*>(QStringLiteral("correctionsMessageChips"));
    QVERIFY(chips);
    // Exercise a long-running stream without routing millions of frames through the test.
    const QList<RTCMMessageCount> counts{{1005, 1234567, 10.0}, {1077, 12345678, 0.2}, {1087, 12345678, 0.2}};
    QVERIFY(chips->setProperty("messageCounts", QVariant::fromValue(counts)));
    QVERIFY(window.show());
    QVERIFY(window.waitForPolish());
    QVERIFY(status->isVisible());
    const auto bounds = status->mapRectToItem(window.contentItem(), status->boundingRect());
    QVERIFY(bounds.left() >= 0 && bounds.right() <= width + 1);

    const auto labels = GPSTest::findItems(chips, [](QQuickItem* item) { return item->objectName() == QStringLiteral("rtcmMessageLabel"); });
    QCOMPARE(labels.size(), counts.size());
    QCOMPARE(labels.first()->property("text").toString(), QStringLiteral(u"1005 \u00d7 1234567, every 10 s"));
    QCOMPARE(labels.last()->property("text").toString(), QStringLiteral(u"1087 \u00d7 12345678, 5 Hz"));
    if (width == 320) {
        QVERIFY(labels.last()->mapToItem(chips, QPointF()).y() > labels.first()->mapToItem(chips, QPointF()).y());
    }
    for (auto* label : labels) {
        QVERIFY(label->isVisible());
        auto* chip = label->parentItem();
        QVERIFY(chip);
        const auto chipBounds = chip->mapRectToItem(chips, chip->boundingRect());
        QVERIFY(chipBounds.left() >= 0 && chipBounds.right() <= chips->width() + 1);
    }

    for (const auto& name : {QStringLiteral("correctionsStreamContent"), QStringLiteral("correctionsQueuedToVehicles")}) {
        auto* row = status->findChild<QQuickItem*>(name);
        QVERIFY(row && row->isVisible());
        QVERIFY(row->mapRectToItem(status, row->boundingRect()).right() <= status->width() + 1);
        verifyLabelFits(row, row->property("labelText").toString(), row->width());
    }

    auto* distance = status->findChild<QQuickItem*>(QStringLiteral("correctionsBaseDistance"));
    auto* latitude = status->findChild<QQuickItem*>(QStringLiteral("correctionsBaseLatitude"));
    auto* longitude = status->findChild<QQuickItem*>(QStringLiteral("correctionsBaseLongitude"));
    QVERIFY(distance && latitude && longitude);
    QVERIFY(distance->isVisible() && !distance->property("labelText").toString().isEmpty());
    verifyLabelFits(distance, distance->property("labelText").toString(), distance->width());
    QVERIFY(distance->implicitWidth() <= distance->width() + 1);
    QVERIFY(distance->mapRectToItem(status, distance->boundingRect()).right() <= status->width() + 1);
    QVERIFY(!latitude->isVisible() && !longitude->isVisible());
}

void GPSIndicatorTest::_pageOffersNtripConnect()
{
    TestFixtures::SettingsFixture saved;
    NTRIPSettings* ntrip = SettingsManager::instance()->ntripSettings();
    saved.setFactValue(ntrip->ntripServerConnectEnabled(), false);
    saved.setFactValue(ntrip->ntripServerHostAddress(), QString());
    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> page = createIndicatorPage(engine, window, nullptr);
    QVERIFY2(page, qPrintable(engine.lastError()));
    auto* section = page->findChild<QObject*>(QStringLiteral("gpsIndicatorNtrip"));
    QVERIFY(section);
    QVERIFY(!section->property("visible").toBool());

    ntrip->ntripServerHostAddress()->setRawValue(QStringLiteral("caster.example"));
    QTRY_VERIFY_WITH_TIMEOUT(section->property("visible").toBool(), TestTimeout::shortMs());
    auto* connect = section->findChild<QObject*>(QStringLiteral("ntripConnectButton"));
    QVERIFY(connect);
    QVERIFY(connect->property("enabled").toBool());

    // The action stays above the correction details, which can fill the drawer.
    const auto* const actions = qobject_cast<QQuickItem*>(section);
    const auto* const corrections = page->findChild<QQuickItem*>(QStringLiteral("gpsIndicatorCorrections"));
    QVERIFY(actions && corrections);
    QCOMPARE(corrections->parentItem(), actions->parentItem());
    const auto siblings = actions->parentItem()->childItems();
    QVERIFY(siblings.indexOf(actions) < siblings.indexOf(corrections));
}

void GPSIndicatorTest::_pageVehicleMeasurements()
{
    TestFixtures::SettingsFixture saved;
    UnitsSettings* const units = SettingsManager::instance()->unitsSettings();
    saved.setFactValue(units->horizontalDistanceUnits(), UnitsSettings::HorizontalDistanceUnitsMeters);
    saved.setFactValue(units->verticalDistanceUnits(), UnitsSettings::VerticalDistanceUnitsFeet);
    Vehicle vehicle(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    auto* gps = vehicle.gpsFactGroup();
    QVERIFY(gps);
    gps->setLiveUpdates(true);
    // The page shows vehicle GPS status only once the vehicle reports GPS telemetry.
    gps->handleMessage(&vehicle, GPSTest::gpsRawMessage({.fixType = GPS_FIX_TYPE_3D_FIX, .eph = UINT16_MAX, .epv = UINT16_MAX, .cog = UINT16_MAX, .satellitesVisible = 10}));
    QVERIFY(gps->telemetryAvailable());
    gps->hdop()->setRawValue(0.8);
    gps->vdop()->setRawValue(1.2);
    gps->horizontalAccuracy()->setRawValue(2.5);
    gps->verticalAccuracy()->setRawValue(4.5);
    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> page = createIndicatorPage(engine, window, &vehicle);
    QVERIFY2(page, qPrintable(engine.lastError()));
    QVERIFY(window.show());
    auto* hdop = page->findChild<QObject*>(QStringLiteral("vehicleGpsHdop"));
    auto* vdop = page->findChild<QObject*>(QStringLiteral("vehicleGpsVdop"));
    auto* horizontal = page->findChild<QObject*>(QStringLiteral("vehicleGpsHorizontalAccuracy"));
    auto* vertical = page->findChild<QObject*>(QStringLiteral("vehicleGpsVerticalAccuracy"));
    QVERIFY(hdop && vdop && horizontal && vertical);
    QCOMPARE(hdop->property("labelText").toString(), gps->hdop()->cookedValueString());
    QCOMPARE(vdop->property("labelText").toString(), gps->vdop()->cookedValueString());
    // Each accuracy follows its application distance units.
    QCOMPARE(horizontal->property("labelText").toString(), QStringLiteral("2.5 m"));
    QCOMPARE(vertical->property("labelText").toString(), QStringLiteral("14.8 ft"));

    // Values the vehicle does not report are hidden.
    gps->horizontalAccuracy()->setRawValue(qQNaN());
    gps->hdop()->setRawValue(qQNaN());
    gps->vdop()->setRawValue(qQNaN());
    QTRY_VERIFY_WITH_TIMEOUT(!horizontal->property("visible").toBool(), TestTimeout::shortMs());
    QVERIFY(!hdop->property("visible").toBool());
    QVERIFY(!vdop->property("visible").toBool());
    QVERIFY(vertical->property("visible").toBool());
    gps->hdop()->setRawValue(0.9);
    QTRY_VERIFY_WITH_TIMEOUT(hdop->property("visible").toBool(), TestTimeout::shortMs());
    QCOMPARE(hdop->property("labelText").toString(), gps->hdop()->cookedValueString());

    QVERIFY(page->setProperty("activeVehicle", QVariant::fromValue(static_cast<Vehicle*>(nullptr))));
    QVERIFY(!hdop->property("visible").toBool());
    QVERIFY(!vertical->property("visible").toBool());
}

void GPSIndicatorTest::_pageFixLabelsFit_data()
{
    QTest::addColumn<int>("width");
    QTest::newRow("wide") << 640;
    QTest::newRow("narrow") << 200;
}

void GPSIndicatorTest::_pageFixLabelsFit()
{
    QFETCH(int, width);
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::ublox));
    AppReceiver base;
    QVERIFY(base.connect());
    settings.saved.setFactValue(base.facts()->fixType(), static_cast<int>(GPSFixQuality::RTKFloat));
    Vehicle vehicle(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    auto* gps = vehicle.gpsFactGroup();
    QVERIFY(gps);
    gps->setLiveUpdates(true);
    gps->handleMessage(&vehicle, GPSTest::gpsRawMessage({.fixType = GPS_FIX_TYPE_RTK_FIXED, .satellitesVisible = 20}));

    GPSTest::QmlWindowFixture window(width, 800);
    GPSTest::QmlEngine engine;
    auto page = createIndicatorPage(engine, window, &vehicle, {{QStringLiteral("availableWidth"), width}});
    QVERIFY2(page, qPrintable(engine.lastError()));
    QVERIFY(window.show());
    QVERIFY(window.waitForPolish());
    auto* item = qobject_cast<QQuickItem*>(page.get());
    QVERIFY(item);
    const qreal statusWidth = qMin(static_cast<qreal>(width), page->property("_preferredStatusWidth").toReal());
    verifyLabelFits(item, gps->lock()->enumStringValue(), statusWidth, width == 200);
    verifyLabelFits(item, base.facts()->fixType()->enumStringValue(), statusWidth, width == 200);
}

void GPSIndicatorTest::_pageSurveyPreview()
{
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::ublox));
    settings.saved.setFactValue(SettingsManager::instance()->unitsSettings()->verticalDistanceUnits(), UnitsSettings::VerticalDistanceUnitsFeet);
    AppReceiver base;
    QVERIFY(base.connect());
    GPSTest::QmlWindowFixture window(200, 900);
    GPSTest::QmlEngine engine;
    auto page = createIndicatorPage(engine, window, nullptr, {{QStringLiteral("availableWidth"), 200}});
    QVERIFY2(page, qPrintable(engine.lastError()));
    auto* reveal = page->findChild<QQuickItem*>(QStringLiteral("rtkShowSurveyPosition"));
    auto* latitude = page->findChild<QQuickItem*>(QStringLiteral("rtkSurveyLatitude"));
    auto* height = page->findChild<QQuickItem*>(QStringLiteral("rtkSurveyHeight"));
    QVERIFY(reveal && latitude && height);
    base.survey(1.0);
    QVERIFY(reveal->isVisible() && !latitude->isVisible() && !height->isVisible());
    QVERIFY(QMetaObject::invokeMethod(reveal, "click"));
    QVERIFY(latitude->isVisible() && height->isVisible());
    QCOMPARE(height->property("labelText").toString(), QStringLiteral("1680.61 ft"));
    base.survey(1.0, true);
    QVERIFY(!reveal->isVisible() && !latitude->isVisible());
    base.survey(0.5);
    QVERIFY(reveal->isVisible() && !latitude->isVisible());
}

void GPSIndicatorTest::_pageResilienceGroups()
{
    Vehicle vehicle(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    auto* gps1 = vehicle.gpsFactGroup();
    auto* gps2 = vehicle.gps2FactGroup();
    QVERIFY(gps1 && gps2);
    for (FactGroup* group : std::initializer_list<FactGroup*>{gps1, gps2}) {
        group->setLiveUpdates(true);
    }
    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> page = createIndicatorPage(engine, window, &vehicle);
    QVERIFY2(page, qPrintable(engine.lastError()));
    auto* first = page->findChild<QObject*>(QStringLiteral("gps1Resilience"));
    auto* second = page->findChild<QObject*>(QStringLiteral("gps2Resilience"));
    QVERIFY(first && second);
    QVERIFY(!first->property("visible").toBool());
    QVERIFY(!second->property("visible").toBool());

    // A primary receiver reporting alone uses the generic heading.
    gps1->handleMessage(&vehicle, gnssIntegrityMessage({.jamming = 3, .spoofing = 1}));
    QTRY_VERIFY_WITH_TIMEOUT(first->property("visible").toBool(), TestTimeout::shortMs());
    QVERIFY(!second->property("visible").toBool());
    QCOMPARE(first->property("heading").toString(), QStringLiteral("GPS Resilience Status"));

    gps2->handleMessage(&vehicle, gnssIntegrityMessage({.id = 1, .jamming = 1, .spoofing = 2}));
    QTRY_VERIFY_WITH_TIMEOUT(second->property("visible").toBool(), TestTimeout::shortMs());
    QVERIFY(first->property("visible").toBool());
    QCOMPARE(first->property("heading").toString(), QStringLiteral("GPS 1 Resilience"));
    QCOMPARE(second->property("heading").toString(), QStringLiteral("GPS 2 Resilience"));
}

void GPSIndicatorTest::_pageResilienceErrors()
{
    using Auth = VehicleGPSFactGroup::AuthenticationState;
    Vehicle vehicle(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    auto* gps1 = vehicle.gpsFactGroup();
    auto* gps2 = vehicle.gps2FactGroup();
    QVERIFY(gps1 && gps2);
    gps1->setLiveUpdates(true);
    gps2->setLiveUpdates(true);
    gps2->handleMessage(&vehicle, gnssIntegrityMessage({.id = 1, .systemErrors = 0x7f}));

    constexpr int width = 200;
    GPSTest::QmlWindowFixture window(width, 900);
    GPSTest::QmlEngine engine;
    auto page = createIndicatorPage(engine, window, &vehicle, {{QStringLiteral("availableWidth"), width}});
    QVERIFY2(page, qPrintable(engine.lastError()));
    QVERIFY(window.show());
    auto* first = page->findChild<QQuickItem*>(QStringLiteral("gps1Resilience"));
    auto* second = page->findChild<QQuickItem*>(QStringLiteral("gps2Resilience"));
    QVERIFY(first && second);
    QVERIFY(!first->isVisible());
    QVERIFY(second->isVisible());
    QCOMPARE(second->property("heading").toString(), QStringLiteral("GPS 2 Resilience"));

    gps1->handleMessage(&vehicle, gnssIntegrityMessage({.authentication = static_cast<uint8_t>(Auth::Initializing), .systemErrors = 8}));
    QVERIFY(first->isVisible());
    QVERIFY(window.waitForPolish());
    verifyLabelFits(first, gps1->systemErrorText(), width);
    verifyLabelFits(first, gps1->authenticationState()->enumStringValue(), width);
    verifyLabelFits(second, gps2->systemErrorText(), width, true);

    gps2->handleMessage(&vehicle, gnssIntegrityMessage({.id = 1}));
    QVERIFY(!second->isVisible());
    QVERIFY(first->isVisible());
    gps1->handleMessage(&vehicle, gnssIntegrityMessage({}));
    QVERIFY(!first->isVisible());
}

void GPSIndicatorTest::_resilienceIcon_data()
{
    using Auth = VehicleGPSFactGroup::AuthenticationState;
    constexpr int NONE = VehicleGPSFactGroup::NOT_REPORTED;
    QTest::addColumn<int>("jamming1");
    QTest::addColumn<int>("jamming2");
    QTest::addColumn<int>("authentication1");
    QTest::addColumn<int>("authentication2");
    QTest::addColumn<QByteArray>("interferenceColor");
    QTest::addColumn<QByteArray>("authenticationColor");
    // Each icon shows the worse of the two receivers; VehicleGPSFactGroupTest covers how one receiver ranks.
    QTest::newRow("unknown-hidden") << NONE << NONE << NONE << NONE << QByteArray() << QByteArray();
    QTest::newRow("second-receiver-only") << NONE << 2 << NONE << int(Auth::Initializing) << QByteArrayLiteral("colorOrange") << QByteArrayLiteral("colorYellow");
    QTest::newRow("worse-first") << 3 << 1 << int(Auth::Error) << int(Auth::Ok) << QByteArrayLiteral("colorRed") << QByteArrayLiteral("colorRed");
    QTest::newRow("worse-second") << 1 << 2 << int(Auth::Ok) << int(Auth::Error) << QByteArrayLiteral("colorOrange") << QByteArrayLiteral("colorRed");
    QTest::newRow("initializing-first") << NONE << NONE << int(Auth::Initializing) << int(Auth::Ok) << QByteArray() << QByteArrayLiteral("colorYellow");
    QTest::newRow("initializing-second") << NONE << NONE << int(Auth::Ok) << int(Auth::Initializing) << QByteArray() << QByteArrayLiteral("colorYellow");
    QTest::newRow("disabled-with-ok") << NONE << NONE << int(Auth::Disabled) << int(Auth::Ok) << QByteArray() << QByteArrayLiteral("colorGreen");
    QTest::newRow("unrecognized-auth-first") << NONE << NONE << 5 << NONE << QByteArray() << QByteArrayLiteral("colorGrey");
    QTest::newRow("unrecognized-auth-second") << NONE << NONE << NONE << 5 << QByteArray() << QByteArrayLiteral("colorGrey");
    QTest::newRow("unrecognized-auth-with-ok") << NONE << NONE << 5 << int(Auth::Ok) << QByteArray() << QByteArrayLiteral("colorGreen");
    QTest::newRow("undefined-first") << 4 << 1 << NONE << NONE << QByteArrayLiteral("colorRed") << QByteArray();
    QTest::newRow("undefined-second") << 1 << 4 << NONE << NONE << QByteArrayLiteral("colorRed") << QByteArray();
}

void GPSIndicatorTest::_resilienceIcon()
{
    QFETCH(int, jamming1);
    QFETCH(int, jamming2);
    QFETCH(int, authentication1);
    QFETCH(int, authentication2);
    QFETCH(QByteArray, interferenceColor);
    QFETCH(QByteArray, authenticationColor);
    VehicleGPSFactGroup gps1;
    VehicleGPSFactGroup gps2(nullptr, nullptr, VehicleGPSFactGroup::ReceiverIndex::Secondary);
    gps1.jammingState()->setRawValue(jamming1);
    gps2.jammingState()->setRawValue(jamming2);
    gps1.authenticationState()->setRawValue(authentication1);
    gps2.authenticationState()->setRawValue(authentication2);
    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> indicator =
        createIndicator(engine, window, {{QStringLiteral("_gps"), QVariant::fromValue(&gps1)}, {QStringLiteral("_gps2"), QVariant::fromValue(&gps2)}});
    QVERIFY2(indicator, qPrintable(engine.lastError()));
    const QGCPalette palette;
    const auto verifyIcon = [&](const char* objectName, const QByteArray& color) {
        auto* icon = indicator->findChild<QObject*>(QLatin1String(objectName));
        QVERIFY(icon);
        QCOMPARE(icon->property("visible").toBool(), !color.isEmpty());
        if (!color.isEmpty()) {
            QCOMPARE(colorOf(icon), palette.property(color.constData()).value<QColor>());
        }
    };
    verifyIcon("gpsInterferenceIcon", interferenceColor);
    verifyIcon("gpsAuthenticationIcon", authenticationColor);
    for (VehicleGPSFactGroup* gps : {&gps1, &gps2}) {
        gps->jammingState()->setRawValue(VehicleGPSFactGroup::NOT_REPORTED);
        gps->authenticationState()->setRawValue(VehicleGPSFactGroup::NOT_REPORTED);
    }
    verifyIcon("gpsInterferenceIcon", QByteArray());
    verifyIcon("gpsAuthenticationIcon", QByteArray());
}

void GPSIndicatorTest::_authenticationExpiry()
{
    using Auth = VehicleGPSFactGroup::AuthenticationState;
    using namespace std::chrono_literals;
    ManualScheduler scheduler;
    VehicleGPSFactGroup gps1(nullptr, &scheduler);
    VehicleGPSFactGroup gps2(nullptr, &scheduler, VehicleGPSFactGroup::ReceiverIndex::Secondary);
    gps2.handleMessage(nullptr, gnssIntegrityMessage({.id = 1, .authentication = static_cast<uint8_t>(Auth::Initializing)}));
    QVERIFY(scheduler.advanceBy(1s));
    gps1.handleMessage(nullptr, gnssIntegrityMessage({.authentication = static_cast<uint8_t>(Auth::Ok)}));

    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    auto indicator = createIndicator(engine, window, {{QStringLiteral("_gps"), QVariant::fromValue(&gps1)}, {QStringLiteral("_gps2"), QVariant::fromValue(&gps2)}});
    QVERIFY2(indicator, qPrintable(engine.lastError()));
    auto* icon = indicator->findChild<QQuickItem*>(QStringLiteral("gpsAuthenticationIcon"));
    QVERIFY(icon && icon->isVisible());
    const QGCPalette palette;
    QCOMPARE(colorOf(icon), palette.colorYellow());

    QVERIFY(scheduler.advanceBy(VehicleGPSFactGroup::GNSS_INTEGRITY_TIMEOUT - 1s));
    QVERIFY(icon->isVisible());
    QCOMPARE(colorOf(icon), palette.colorGreen());
    QVERIFY(scheduler.advanceBy(1s));
    QVERIFY(!icon->isVisible());
}

void GPSIndicatorTest::_showsReceiverWithoutVehicleGPS_data()
{
    using State = GPSCorrectionManager::State;
    QTest::addColumn<int>("role");
    QTest::addColumn<int>("fixType");
    QTest::addColumn<bool>("surveying");
    QTest::addColumn<bool>("valid");
    QTest::addColumn<int>("correctionState");
    QTest::addColumn<QString>("label");
    QTest::addColumn<QString>("detail");
    QTest::newRow("passive-position-only") << int(RTKSettings::Passive) << 3 << false << false << int(State::Inactive) << "GNSS"
                                           << "3D";
    QTest::newRow("passive-float") << int(RTKSettings::Passive) << 5 << false << false << int(State::Waiting) << "RTK"
                                   << "Float";
    QTest::newRow("base-surveying") << int(RTKSettings::ConfiguredBase) << 0 << true << false << int(State::Waiting) << "RTK"
                                    << "Survey";
    QTest::newRow("base-fixed") << int(RTKSettings::ConfiguredBase) << 0 << false << true << int(State::Fresh) << "RTK"
                                << "Base";
    QTest::newRow("base-awaiting-position") << int(RTKSettings::ConfiguredBase) << 0 << false << false << int(State::Waiting) << "RTK"
                                            << "Waiting";
}

void GPSIndicatorTest::_showsReceiverWithoutVehicleGPS()
{
    QFETCH(int, role);
    QFETCH(int, fixType);
    QFETCH(bool, surveying);
    QFETCH(bool, valid);
    QFETCH(int, correctionState);
    QFETCH(QString, label);
    QFETCH(QString, detail);
    ScriptedReceiverWorkerFactory workers;
    GPSReceiver receiver;
    receiver.setWorkerFactory(workers.workerFactory());
    GPSReceiver::Configuration configuration = receiverConfiguration();
    configuration.receiverRole = static_cast<RTKSettings::ReceiverRole>(role);
    useTcp(configuration);
    receiver.setConfiguration(configuration);
    QVERIFY(receiver.connectReceiver());
    QCOMPARE(int(receiver.activeRole()), role);
    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> indicator =
        createIndicator(engine, window, {{QStringLiteral("_receiver"), QVariant::fromValue(&receiver)}, {QStringLiteral("_correctionState"), correctionState}});
    QVERIFY2(indicator, qPrintable(engine.lastError()));
    QVERIFY(indicator->property("showIndicator").toBool());
    auto* rtkLabel = indicator->findChild<QObject*>(QStringLiteral("gpsCorrectionsLabel"));
    auto* satellites = indicator->findChild<QObject*>(QStringLiteral("gpsSatelliteCount"));
    auto* detailLabel = indicator->findChild<QObject*>(QStringLiteral("gpsDetail"));
    QVERIFY(rtkLabel && satellites && detailLabel);
    QCOMPARE(rtkLabel->property("visible").toBool(), correctionState != int(GPSCorrectionManager::State::Inactive));
    QVERIFY(!satellites->property("visible").toBool());

    auto* const worker = workers.current();
    worker->ready();
    worker->position(fixReport(gpsFixQualityFromValue(fixType)));
    worker->satellites({.used = 9});
    worker->survey({.valid = valid, .active = surveying});
    QVERIFY(rtkLabel->property("visible").toBool());
    QCOMPARE(rtkLabel->property("text").toString(), label);
    QVERIFY(satellites->property("visible").toBool());
    QCOMPARE(satellites->property("text").toString(), QStringLiteral("9"));
    QCOMPARE(detailLabel->property("text").toString(), detail);
}

void GPSIndicatorTest::_showsPositionReceiverWithoutGnssReceiver()
{
    // The application's two receivers: the GNSS receiver, a base, and the position receiver, which is only read.
    ScriptedGPSReceiver gnss;
    ScriptedGPSReceiver position;
    for (GPSReceiver* const receiver : {&gnss.receiver, &position.receiver}) {
        receiver->facts()->setLiveUpdates(true);
    }
    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    std::unique_ptr<QObject> indicator = createIndicator(
        engine, window,
        {{QStringLiteral("_receiver"), QVariant::fromValue(&gnss.receiver)},
         {QStringLiteral("_positionReceiver"), QVariant::fromValue(&position.receiver)},
         {QStringLiteral("_correctionState"), int(GPSCorrectionManager::State::Inactive)}});
    QVERIFY2(indicator, qPrintable(engine.lastError()));
    auto* label = indicator->findChild<QObject*>(QStringLiteral("gpsCorrectionsLabel"));
    auto* satellites = indicator->findChild<QObject*>(QStringLiteral("gpsSatelliteCount"));
    auto* detail = indicator->findChild<QObject*>(QStringLiteral("gpsDetail"));
    QVERIFY(label && satellites && detail);
    const QGCPalette palette;
    const auto shown = [&] {
        return satellites->property("visible").toBool() ? QStringLiteral("%1 %2").arg(satellites->property("text").toString(), detail->property("text").toString()) : QString();
    };
    const auto report = [](ScriptedGPSReceiver& receiver, int used, GPSIntegrityReport::AntennaState antenna) {
        GPSPositionReport fix = fixReport(GPSFixQuality::Fix3D);
        fix.integrity.antenna.state = antenna;
        receiver.workers.current()->position(fix);
        GPSSatelliteReport counted;
        counted.used = used;
        receiver.workers.current()->satellites(counted);
    };
    QVERIFY(shown().isEmpty());
    QVERIFY(!label->property("visible").toBool());

    // The position receiver alone is shown as the GNSS receiver is: the satellites it uses and its fix.
    QVERIFY(connectOverTcp(position.receiver, receiverConfiguration(kPassiveManufacturer)));
    position.workers.current()->ready();
    report(position, 7, GPSIntegrityReport::AntennaState::Ok);
    QCOMPARE(shown(), QStringLiteral("7 3D"));
    QVERIFY(label->property("visible").toBool());
    QCOMPARE(colorOf(label), palette.textPrimary());
    // Its warnings want attention as the GNSS receiver's do.
    report(position, 7, GPSIntegrityReport::AntennaState::Open);
    QCOMPARE(colorOf(label), palette.colorOrange());

    // A connected GNSS receiver comes first, a base in a word, and the position receiver's warning stays.
    QVERIFY(connectOverTcp(gnss.receiver));
    gnss.workers.current()->ready();
    report(gnss, 12, GPSIntegrityReport::AntennaState::Ok);
    gnss.workers.current()->survey({.valid = true});
    QCOMPARE(shown(), QStringLiteral("12 Base"));
    QCOMPARE(colorOf(label), palette.colorOrange());
    report(position, 7, GPSIntegrityReport::AntennaState::Ok);
    QCOMPARE(colorOf(label), palette.textPrimary());

    // Without it, the position receiver is shown again.
    gnss.receiver.disconnectReceiver();
    QCOMPARE(shown(), QStringLiteral("7 3D"));
    position.receiver.disconnectReceiver();
    QVERIFY(shown().isEmpty());
}

void GPSIndicatorTest::_overdueSurvey()
{
    using namespace std::chrono_literals;
    ScriptedGPSReceiver harness;
    QVERIFY(connectOverTcp(harness.receiver));
    auto* worker = harness.workers.current();
    worker->ready();
    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    auto indicator = createIndicator(
        engine, window, {{QStringLiteral("_receiver"), QVariant::fromValue(&harness.receiver)}, {QStringLiteral("_correctionState"), int(GPSCorrectionManager::State::Waiting)}});
    QVERIFY2(indicator, qPrintable(engine.lastError()));
    auto* label = indicator->findChild<QQuickItem*>(QStringLiteral("gpsCorrectionsLabel"));
    auto* detail = indicator->findChild<QQuickItem*>(QStringLiteral("gpsDetail"));
    QVERIFY(label && detail);
    worker->survey({.meanAccuracyMeters = 3.0, .duration = 359s, .active = true});
    QCOMPARE(label->property("text").toString(), QStringLiteral("RTK"));
    QCOMPARE(detail->property("text").toString(), QStringLiteral("Survey"));
    worker->survey({.meanAccuracyMeters = 3.0, .duration = 360s, .active = true});
    QCOMPARE(label->property("text").toString(), QStringLiteral("RTK!"));
    QCOMPARE(detail->property("text").toString(), QStringLiteral("Overdue"));

    Vehicle vehicle(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    reportRtkFix(vehicle);
    QVERIFY(indicator->setProperty("_activeVehicle", QVariant::fromValue(&vehicle)));
    QCOMPARE(detail->property("text").toString(), vehicle.gpsFactGroup()->hdop()->cookedValueString());
    QCOMPARE(label->property("text").toString(), QStringLiteral("RTK!"));
    worker->survey({.meanAccuracyMeters = 2.0, .duration = 361s, .active = true});
    QCOMPARE(label->property("text").toString(), QStringLiteral("RTK"));
    worker->survey({.meanAccuracyMeters = 3.0, .duration = 362s, .active = true});
    harness.receiver.disconnectReceiver();
    QCOMPARE(label->property("text").toString(), QStringLiteral("RTK"));
}

void GPSIndicatorTest::_fixedBaseMismatch()
{
    TestFixtures::SettingsFixture saved;
    Fact* const distanceUnits = SettingsManager::instance()->unitsSettings()->horizontalDistanceUnits();
    saved.setFactValue(distanceUnits, UnitsSettings::HorizontalDistanceUnitsMeters);
    ScriptedGPSReceiver harness;
    auto config = receiverConfiguration();
    config.base.mode = GPSBaseStationConfig::Fixed{.position = kSurveyedPosition, .accuracyMeters = 0.5f};
    QVERIFY(connectOverTcp(harness.receiver, config));
    auto* worker = harness.workers.current();
    worker->ready();
    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    auto indicator = createIndicator(
        engine, window, {{QStringLiteral("_receiver"), QVariant::fromValue(&harness.receiver)}, {QStringLiteral("_correctionState"), int(GPSCorrectionManager::State::Waiting)}});
    QVERIFY2(indicator, qPrintable(engine.lastError()));
    auto status = engine.create(GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Receiver/GPSReceiverStatus.qml")),
                                {{QStringLiteral("receiver"), QVariant::fromValue(&harness.receiver)}, {QStringLiteral("width"), 200}});
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* label = indicator->findChild<QQuickItem*>(QStringLiteral("gpsCorrectionsLabel"));
    auto* detail = indicator->findChild<QQuickItem*>(QStringLiteral("gpsDetail"));
    auto* message = status->findChild<QQuickItem*>(QStringLiteral("rtkReceiverStatus"));
    QVERIFY(label && detail && message);
    worker->survey({.active = true, .fixedCheck = GPSFixedBaseCheck{}});
    QCOMPARE(detail->property("text").toString(), QStringLiteral("Waiting"));
    QVERIFY(!message->property("warning").toBool());
    worker->survey({.valid = true, .fixedCheck = GPSFixedBaseCheck{GPSFixedBaseCheck::Result::Implausible, 250.}});
    QCOMPARE(label->property("text").toString(), QStringLiteral("RTK!"));
    QCOMPARE(detail->property("text").toString(), QStringLiteral("Check site"));
    QVERIFY(message->property("warning").toBool());
    QVERIFY(message->property("text").toString().contains(QStringLiteral("250")));
    distanceUnits->setRawValue(UnitsSettings::HorizontalDistanceUnitsFeet);
    QVERIFY(message->property("text").toString().contains(QStringLiteral("%L1 ft").arg(820.2, 0, 'f', 1)));
    QVERIFY(message->property("warning").toBool());

    Vehicle vehicle(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    reportRtkFix(vehicle);
    QVERIFY(indicator->setProperty("_activeVehicle", QVariant::fromValue(&vehicle)));
    QCOMPARE(detail->property("text").toString(), vehicle.gpsFactGroup()->hdop()->cookedValueString());
    QCOMPARE(label->property("text").toString(), QStringLiteral("RTK!"));
    harness.receiver.disconnectReceiver();
    QCOMPARE(label->property("text").toString(), QStringLiteral("RTK"));
    QVERIFY(!message->property("warning").toBool());
}

void GPSIndicatorTest::_labelFollowsVehicleFix_data()
{
    using State = GPSCorrectionManager::State;
    QTest::addColumn<int>("fixType");
    QTest::addColumn<int>("correctionState");
    QTest::addColumn<bool>("shown");
    QTest::addColumn<QString>("label");
    QTest::addColumn<bool>("warning");
    const auto row = [](const char* name, int fixType, State corrections, bool shown, const char* label, bool warning) {
        QTest::newRow(name) << fixType << int(corrections) << shown << label << warning;
    };
    row("3d-without-corrections", GPS_FIX_TYPE_3D_FIX, State::Inactive, false, "GNSS", false);
    row("3d-corrections-waiting", GPS_FIX_TYPE_3D_FIX, State::Waiting, true, "GNSS", true);
    row("3d-corrections-fresh", GPS_FIX_TYPE_3D_FIX, State::Fresh, true, "GNSS", true);
    row("dgps-corrections-fresh", GPS_FIX_TYPE_DGPS, State::Fresh, true, "GNSS", true);
    row("float", GPS_FIX_TYPE_RTK_FLOAT, State::Fresh, true, "Float", false);
    row("fixed", GPS_FIX_TYPE_RTK_FIXED, State::Fresh, true, "RTK", false);
    // The vehicle still has its fix after the stream stopped.
    row("fixed-corrections-waiting", GPS_FIX_TYPE_RTK_FIXED, State::Waiting, true, "RTK", true);
    // Corrections that reach the vehicle another way.
    row("fixed-without-corrections", GPS_FIX_TYPE_RTK_FIXED, State::Inactive, true, "RTK", false);
}

void GPSIndicatorTest::_labelFollowsVehicleFix()
{
    QFETCH(int, fixType);
    QFETCH(int, correctionState);
    QFETCH(bool, shown);
    QFETCH(QString, label);
    QFETCH(bool, warning);
    Vehicle vehicle(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    auto* gps = vehicle.gpsFactGroup();
    QVERIFY(gps);
    gps->setLiveUpdates(true);
    gps->handleMessage(&vehicle, GPSTest::gpsRawMessage({.fixType = static_cast<uint8_t>(fixType), .satellitesVisible = 12}));
    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    auto indicator = createIndicator(engine, window, {{QStringLiteral("_gps"), QVariant::fromValue(gps)}, {QStringLiteral("_correctionState"), correctionState}});
    QVERIFY2(indicator, qPrintable(engine.lastError()));
    auto* fixLabel = indicator->findChild<QObject*>(QStringLiteral("gpsCorrectionsLabel"));
    QVERIFY(fixLabel);
    QCOMPARE(fixLabel->property("visible").toBool(), shown);
    QCOMPARE(fixLabel->property("text").toString(), label);
    const QGCPalette palette;
    QCOMPARE(colorOf(fixLabel), warning ? palette.colorOrange() : palette.textPrimary());

    QVERIFY(indicator->setProperty("_correctionsDelayed", true));
    QCOMPARE(colorOf(fixLabel), palette.colorOrange());

    // The label follows the fix the vehicle reports next.
    gps->handleMessage(&vehicle, GPSTest::gpsRawMessage({.fixType = GPS_FIX_TYPE_RTK_FLOAT, .satellitesVisible = 12}));
    QCOMPARE(fixLabel->property("text").toString(), QStringLiteral("Float"));
    QVERIFY(fixLabel->property("visible").toBool());
}

void GPSIndicatorTest::_receiverAntennaWarning()
{
    ScriptedGPSReceiver harness;
    GPSReceiver& receiver = harness.receiver;
    GPSReceiverFactGroup& facts = *receiver.facts();
    facts.setLiveUpdates(true);
    GPSTest::QmlWindowFixture window;
    GPSTest::QmlEngine engine;
    auto status = engine.create(GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/Receiver/GPSReceiverStatus.qml")),
                                {{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())}, {QStringLiteral("receiver"), QVariant::fromValue(&receiver)}});
    QVERIFY2(status, qPrintable(engine.lastError()));
    std::unique_ptr<QObject> indicator = createIndicator(
        engine, window, {{QStringLiteral("_receiver"), QVariant::fromValue(&receiver)}, {QStringLiteral("_correctionState"), int(GPSCorrectionManager::State::Inactive)}});
    QVERIFY2(indicator, qPrintable(engine.lastError()));
    auto* antenna = status->findChild<QObject*>(QStringLiteral("rtkAntenna"));
    auto* label = indicator->findChild<QObject*>(QStringLiteral("gpsCorrectionsLabel"));
    QVERIFY(antenna && label);
    const QGCPalette palette;
    QVERIFY(connectOverTcp(receiver));
    harness.workers.current()->ready();
    // A receiver without antenna supervision shows no row.
    QVERIFY(!antenna->property("visible").toBool());
    QCOMPARE(colorOf(label), palette.textPrimary());
    for (const auto& [state, text, warning] :
         {std::tuple{GPSIntegrityReport::AntennaState::Ok, QStringLiteral("OK"), false}, std::tuple{GPSIntegrityReport::AntennaState::Open, QStringLiteral("Open"), true},
          std::tuple{GPSIntegrityReport::AntennaState::Short, QStringLiteral("Short"), true}}) {
        facts.antennaState()->setRawValue(static_cast<int>(state));
        QVERIFY(antenna->property("visible").toBool());
        QCOMPARE(antenna->property("labelText").toString(), text);
        // A fault colours the indicator as jamming does.
        QCOMPARE(colorOf(label), warning ? palette.colorOrange() : palette.textPrimary());
    }
    receiver.disconnectReceiver();
    QVERIFY(!antenna->property("visible").toBool());
    QCOMPARE(colorOf(label), palette.textPrimary());
}

UT_REGISTER_TEST(GPSIndicatorTest, TestLabel::Unit)
