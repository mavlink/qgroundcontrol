#include "GPSSatelliteViewTest.h"

#include <cmath>

#include <QtQuick/QQuickItem>
#include <QtTest/QSignalSpy>

#include "GPSReceiverFactGroup.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"
#include "Support/GPSQmlTestHelpers.h"

using namespace GPSTest;

namespace {

using Use = GPSSatellite::Use;

GPSSatelliteReport observations()
{
    return {.inView = 6,
            .used = 3,
            .constellations = {{GPSConstellation::GPS, 3, 2}, {GPSConstellation::GLONASS, 1, 1}, {GPSConstellation::Galileo, 1, {}}, {GPSConstellation::SBAS, 1, 0}},
            .satellites = {{GPSConstellation::GPS, 2, 0, 90, true, 44, Use::Used},
                           {GPSConstellation::GPS, 5, 0, 0, true, 50, Use::Used},
                           {GPSConstellation::GPS, 12, 0, 0, false, 0, Use::Unused},
                           {GPSConstellation::GLONASS, 7, 90, 0, true, 40, Use::Used},
                           {GPSConstellation::Galileo, 11, 270, 30, true, 25},
                           {GPSConstellation::SBAS, 136, 194, -4, true, 35, Use::Unused}}};
}

GPSSatelliteReport singleObservation()
{
    return {.inView = 1, .used = 0, .constellations = {{GPSConstellation::GPS, 1, 0}}, .satellites = {{GPSConstellation::GPS, 12, 0, 0, false, 0, Use::Unused}}};
}

struct StatusPanel
{
    ScriptedGPSReceiver harness;
    std::unique_ptr<QObject> status;
    QQuickItem* view = nullptr;
    QQuickItem* toggle = nullptr;

    bool create(QmlEngine& engine, QmlWindowFixture& window, int width, int x = 0, GPSReceiver::Configuration configuration = receiverConfiguration())
    {
        if (!connectOverTcp(harness.receiver, configuration)) {
            return false;
        }
        harness.workers.current()->ready();
        status = engine.create(
            sourceQmlUrl(QStringLiteral("GPS/Qml/Receiver/GPSReceiverStatus.qml")),
            {{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())},
             {QStringLiteral("receiver"), QVariant::fromValue(&harness.receiver)},
             {QStringLiteral("width"), width},
             {QStringLiteral("x"), x}});
        if (!status) {
            return false;
        }
        view = status->findChild<QQuickItem*>(QStringLiteral("gpsSatelliteView"));
        toggle = status->findChild<QQuickItem*>(QStringLiteral("gpsSatelliteViewToggle"));
        return view && toggle;
    }

    void publish(const GPSSatelliteReport& report) { harness.workers.current()->satellites(report); }

    bool expand(QmlWindowFixture& window)
    {
        publish(observations());
        if (!window.waitForPolish() || !toggle->isVisible()) {
            return false;
        }
        clickItem(toggle);
        return window.waitForPolish() && !visibleItems(view, "gpsSatelliteBar").isEmpty();
    }
};

struct ReceiverScene
{
    explicit ReceiverScene(int width)
        : window(width, 880)
    {}

    bool show()
    {
        // The Fly View map handles clicks that pass through its drawer.
        map = engine.create(QByteArray("import QtQuick\nItem { id: map; anchors.fill: parent; property int clicks: 0; TapHandler { onTapped: ++map.clicks } }"),
                            {{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())}});
        return map && panel.create(engine, window, window.window()->width()) && window.show();
    }

    QmlWindowFixture window;
    QmlEngine engine;
    std::unique_ptr<QObject> map;
    StatusPanel panel;
};

}  // namespace

void GPSSatelliteViewTest::_receiverStatus_data()
{
    QTest::addColumn<int>("width");
    QTest::newRow("drawer") << 260;
    QTest::newRow("settings") << 880;
}

void GPSSatelliteViewTest::_receiverStatus()
{
    QFETCH(int, width);
    ReceiverScene scene(width);
    QVERIFY2(scene.show(), qPrintable(scene.engine.lastError()));
    auto& panel = scene.panel;
    auto* facts = panel.harness.receiver.facts();
    QVERIFY(!panel.view->isVisible());
    panel.publish({.used = 8});
    QVERIFY(!panel.view->isVisible());
    QSignalSpy totals(facts->numSatellitesUsed(), &Fact::valueChanged);
    panel.publish(observations());
    QCOMPARE(totals.size(), 1);
    QVERIFY(scene.window.waitForPolish());
    QVERIFY(panel.view->isVisible());
    verifyLabelFits(panel.view, QStringLiteral("GPS 2/3"), panel.view->width());
    verifyLabelFits(panel.view, QStringLiteral("Galileo –/1"), panel.view->width());
    verifyLabelFits(panel.view, QStringLiteral("SBAS 0/1"), panel.view->width());
    QVERIFY(panel.toggle->isVisible());
    QVERIFY(!panel.view->findChild<QQuickItem*>(QStringLiteral("gpsSkyPlot")));
    QVERIFY(panel.expand(scene.window));
    clickItem(panel.toggle);
    QVERIFY(visibleItems(panel.view, "gpsSatelliteBar").isEmpty());
    panel.harness.receiver.disconnectReceiver();
    QVERIFY(!panel.view->isVisible());
    QVERIFY(facts->satellites().isEmpty());
    QVERIFY(facts->constellations().isEmpty());
}

void GPSSatelliteViewTest::_skyPlot_data()
{
    _receiverStatus_data();
}

void GPSSatelliteViewTest::_skyPlot()
{
    QFETCH(int, width);
    ReceiverScene scene(width);
    QVERIFY2(scene.show() && scene.panel.expand(scene.window), qPrintable(scene.engine.lastError()));
    auto* view = scene.panel.view;
    auto* plot = view->findChild<QQuickItem*>(QStringLiteral("gpsSkyPlot"));
    QVERIFY(plot && plot->isVisible());
    const auto markers = visibleItems(plot, "gpsSkyPlotSatellite");
    QCOMPARE(markers.size(), 4);
    const auto center = plot->boundingRect().center();
    const auto point = [&](int i) { return markers[i]->mapToItem(plot, markers[i]->boundingRect().center()); };
    QVERIFY(QLineF(point(0), center).length() < 1);
    QVERIFY(std::abs(point(1).x() - center.x()) < 1 && point(1).y() < center.y());
    QVERIFY(std::abs(point(2).y() - center.y()) < 1 && point(2).x() > center.x());
    QVERIFY(point(3).x() < center.x());
    QVERIFY(markers[0]->property("radius").toReal() > 0);
    QCOMPARE(markers[3]->property("radius").toReal(), 0);
    verifyLabelFits(view, QStringLiteral("E11?"), view->width());
    const auto levels = visibleItems(view, "gpsSatelliteBarLevel");
    QCOMPARE(levels.size(), 6);
    QVERIFY(std::abs(levels[1]->height() - 2 * levels[4]->height()) < 1);
    QCOMPARE(levels[2]->height(), 0);
    verifyItemsFit(view, "gpsConstellationCount");
    verifyItemsFit(view, "gpsSatelliteBar");
    verifyItemsFit(view, "gpsSkyPlotSatellite");
}

void GPSSatelliteViewTest::_selection_data()
{
    _receiverStatus_data();
}

void GPSSatelliteViewTest::_selection()
{
    QFETCH(int, width);
    ReceiverScene scene(width);
    QVERIFY2(scene.show(), qPrintable(scene.engine.lastError()));
    QTest::mouseClick(scene.window.window(), Qt::LeftButton, Qt::NoModifier, QPoint(width / 2, scene.window.window()->height() - 10));
    QCOMPARE(scene.map->property("clicks").toInt(), 1);
    QVERIFY(scene.panel.expand(scene.window));
    auto* view = scene.panel.view;
    auto* plot = view->findChild<QQuickItem*>(QStringLiteral("gpsSkyPlot"));
    QVERIFY(plot);
    const auto markers = visibleItems(plot, "gpsSkyPlotSatellite");
    const auto bars = visibleItems(view, "gpsSatelliteBar");
    QCOMPARE(markers.size(), 4);
    QCOMPARE(bars.size(), 6);
    auto report = observations();
    clickItem(markers[2]);
    auto* details = view->findChild<QQuickItem*>(QStringLiteral("gpsSatelliteDetails"));
    QVERIFY(details);
    const auto text = [details] { return details->property("text").toString(); };
    QVERIFY2(text().contains(QStringLiteral("GLONASS 7")), qPrintable(text()));
    QVERIFY(text().contains(QStringLiteral("90°")));
    QVERIFY(bars[3]->property("highlighted").toBool());
    report.satellites[3].signalDbHz = 39;
    scene.panel.publish(report);
    const auto updated = visibleItems(view, "gpsSatelliteBar");
    QCOMPARE(updated.size(), bars.size());
    QCOMPARE(updated[3], bars[3]);
    QVERIFY(text().contains(QStringLiteral("39 dB-Hz")));
    QVERIFY(scene.window.waitForPolish());
    clickItem(bars[4]);
    QVERIFY2(text().contains(QStringLiteral("Use unknown")), qPrintable(text()));
    QCOMPARE(scene.map->property("clicks").toInt(), 1);
    scene.panel.publish(singleObservation());
    QVERIFY(!plot->isVisible());
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 1);
    QVERIFY(!text().contains(QStringLiteral("Galileo")));
    scene.panel.publish(report);
    QVERIFY(scene.window.waitForPolish());
    QCOMPARE(text(), QStringLiteral("Select a satellite for details."));
}

void GPSSatelliteViewTest::_filters_data()
{
    _receiverStatus_data();
}

void GPSSatelliteViewTest::_filters()
{
    QFETCH(int, width);
    ReceiverScene scene(width);
    QVERIFY2(scene.show() && scene.panel.expand(scene.window), qPrintable(scene.engine.lastError()));
    auto* view = scene.panel.view;
    const auto chips = visibleItems(view, "gpsConstellationCount");
    QCOMPARE(chips.size(), 4);
    auto* usedOnly = view->findChild<QQuickItem*>(QStringLiteral("gpsSatellitesUsedOnly"));
    QVERIFY(usedOnly && usedOnly->isVisible());
    const auto check = [&scene, view](int bars, int markers) {
        QVERIFY(scene.window.waitForPolish());
        QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), bars);
        QCOMPARE(visibleItems(view, "gpsSkyPlotSatellite").size(), markers);
        QCOMPARE(visibleItems(view, "gpsConstellationCount").size(), 4);
        if (bars < 6) {
            verifyLabelFits(view, QStringLiteral("Filter matches %1 of 6.").arg(bars), view->width());
        } else {
            QVERIFY(visibleItems(view, "gpsSatelliteFilterCount").isEmpty());
        }
    };

    clickItem(chips[0]);
    check(3, 2);
    clickItem(usedOnly);
    check(2, 2);
    clickItem(chips[2]);  // Galileo has no reported usage.
    check(0, 0);
    verifyLabelFits(view, QStringLiteral("No satellites match the filters."), view->width());
    clickItem(chips[2]);
    check(3, 3);
    clickItem(usedOnly);
    check(6, 4);
    QCOMPARE(scene.map->property("clicks").toInt(), 0);
    auto* facts = scene.panel.harness.receiver.facts();
    QCOMPARE(facts->numSatellites()->rawValue().toInt(), 6);
    QCOMPARE(facts->numSatellitesUsed()->rawValue().toInt(), 3);
    clickItem(chips[2]);
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 1);
    scene.panel.publish(singleObservation());
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 1);
    scene.panel.publish(observations());
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 6);
}

void GPSSatelliteViewTest::_dualReceivers_data()
{
    QTest::addColumn<bool>("disconnectBase");
    QTest::newRow("base-disconnects") << true;
    QTest::newRow("position-disconnects") << false;
}

void GPSSatelliteViewTest::_dualReceivers()
{
    QFETCH(bool, disconnectBase);
    QmlWindowFixture window(960, 1200);  // Fits the taller text of a system without fonts
    QmlEngine engine;
    StatusPanel base;
    StatusPanel position;
    QVERIFY2(base.create(engine, window, 480), qPrintable(engine.lastError()));
    QVERIFY2(position.create(engine, window, 480, 480, receiverConfiguration(kPassiveManufacturer)), qPrintable(engine.lastError()));
    QVERIFY(window.show());
    QVERIFY(base.expand(window));
    QVERIFY(position.expand(window));

    const auto baseChips = visibleItems(base.view, "gpsConstellationCount");
    const auto positionChips = visibleItems(position.view, "gpsConstellationCount");
    QCOMPARE(baseChips.size(), 4);
    QCOMPARE(positionChips.size(), 4);
    clickItem(baseChips[0]);
    clickItem(base.view->findChild<QQuickItem*>(QStringLiteral("gpsSatellitesUsedOnly")));
    QVERIFY(window.waitForPolish());
    QCOMPARE(visibleItems(base.view, "gpsSatelliteBar").size(), 2);
    QCOMPARE(visibleItems(position.view, "gpsSatelliteBar").size(), 6);
    clickItem(positionChips[2]);
    QVERIFY(window.waitForPolish());
    const auto baseBars = visibleItems(base.view, "gpsSatelliteBar");
    const auto positionBars = visibleItems(position.view, "gpsSatelliteBar");
    QCOMPARE(baseBars.size(), 2);
    QCOMPARE(positionBars.size(), 1);
    QCOMPARE(baseBars.first()->property("code").toString(), QStringLiteral("G02"));
    QCOMPARE(positionBars.first()->property("code").toString(), QStringLiteral("E11"));
    clickItem(baseBars.first());
    QVERIFY(!positionBars.first()->property("highlighted").toBool());
    clickItem(positionBars.first());
    QVERIFY(baseBars.first()->property("highlighted").toBool());
    QVERIFY(positionBars.first()->property("highlighted").toBool());

    auto& departing = disconnectBase ? base : position;
    auto& remaining = disconnectBase ? position : base;
    departing.harness.receiver.disconnectReceiver();
    QVERIFY(window.waitForPolish());
    QVERIFY(!departing.view->isVisible());
    QVERIFY(remaining.view->isVisible());
    const auto bars = visibleItems(remaining.view, "gpsSatelliteBar");
    QCOMPARE(bars.size(), disconnectBase ? 1 : 2);
    QVERIFY(bars.first()->property("highlighted").toBool());
    QCOMPARE(remaining.harness.receiver.facts()->satellites().size(), 6);
}

UT_REGISTER_TEST(GPSSatelliteViewTest)
