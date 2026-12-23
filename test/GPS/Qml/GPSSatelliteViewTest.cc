#include "GPSSatelliteViewTest.h"

#include <cmath>

#include <QtQuick/QQuickItem>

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

struct ReceiverScene
{
    explicit ReceiverScene(int width)
        : window(width, 880)
    {}

    /// Shows a component of the connected receiver above a map, which handles the clicks that pass through it.
    bool show(const QString& component, const QVariantMap& properties)
    {
        if (!connectOverTcp(harness.receiver)) {
            return false;
        }
        harness.workers.current()->ready();
        map = engine.create(QByteArray("import QtQuick\nItem { id: map; anchors.fill: parent; property int clicks: 0; TapHandler { onTapped: ++map.clicks } }"),
                            {{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())}});
        QVariantMap initial = properties;
        initial.insert(QStringLiteral("parent"), QVariant::fromValue(window.contentItem()));
        initial.insert(QStringLiteral("width"), window.window()->width());
        object = engine.create(sourceQmlUrl(component), initial);
        view = qobject_cast<QQuickItem*>(object.get());
        return map && view && window.show();
    }

    bool showStatus() { return show(QStringLiteral("GPS/Qml/Receiver/GPSReceiverStatus.qml"), {{QStringLiteral("receiver"), QVariant::fromValue(&harness.receiver)}}); }

    bool showSatellites()
    {
        if (!show(QStringLiteral("GPS/Qml/Satellites/GPSSatelliteView.qml"), {{QStringLiteral("facts"), QVariant::fromValue(harness.receiver.facts())}})) {
            return false;
        }
        publish(observations());
        return window.waitForPolish() && !visibleItems(view, "gpsSatelliteBar").isEmpty();
    }

    void publish(const GPSSatelliteReport& report) { harness.workers.current()->satellites(report); }

    ScriptedGPSReceiver harness;
    QmlWindowFixture window;
    QmlEngine engine;
    std::unique_ptr<QObject> map;
    std::unique_ptr<QObject> object;
    QQuickItem* view = nullptr;
};

}  // namespace

void GPSSatelliteViewTest::_receiverStatus_data()
{
    QTest::addColumn<int>("width");
    QTest::newRow("narrow") << 260;
    QTest::newRow("wide") << 880;
}

void GPSSatelliteViewTest::_receiverStatus()
{
    QFETCH(int, width);
    ReceiverScene scene(width);
    QVERIFY2(scene.showStatus(), qPrintable(scene.engine.lastError()));
    auto* const status = scene.view;
    auto* const facts = scene.harness.receiver.facts();
    QVERIFY(visibleItems(status, "gpsConstellationCount").isEmpty());
    scene.publish({.used = 8});
    QVERIFY(visibleItems(status, "gpsConstellationCount").isEmpty());
    // A receiver can report totals without its satellites.
    GPSSatelliteReport totalsOnly = observations();
    totalsOnly.satellites.clear();
    scene.publish(totalsOnly);
    QCOMPARE(visibleItems(status, "gpsConstellationCount").size(), 4);
    QVERIFY(visibleItems(status, "gpsShowSignals").isEmpty());
    scene.publish(observations());
    QVERIFY(scene.window.waitForPolish());
    verifyLabelFits(status, QStringLiteral("GPS 2/3"), status->width());
    verifyLabelFits(status, QStringLiteral("Galileo –/1"), status->width());
    verifyLabelFits(status, QStringLiteral("SBAS 0/1"), status->width());
    QCOMPARE(visibleItems(status, "gpsShowSignals").size(), 1);
    scene.harness.receiver.disconnectReceiver();
    QVERIFY(visibleItems(status, "gpsConstellationCount").isEmpty());
    QVERIFY(visibleItems(status, "gpsShowSignals").isEmpty());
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
    QVERIFY2(scene.showSatellites(), qPrintable(scene.engine.lastError()));
    auto* view = scene.view;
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
    QVERIFY2(scene.showSatellites(), qPrintable(scene.engine.lastError()));
    QTest::mouseClick(scene.window.window(), Qt::LeftButton, Qt::NoModifier, QPoint(width / 2, scene.window.window()->height() - 10));
    QCOMPARE(scene.map->property("clicks").toInt(), 1);
    auto* view = scene.view;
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
    scene.publish(report);
    const auto updated = visibleItems(view, "gpsSatelliteBar");
    QCOMPARE(updated.size(), bars.size());
    QCOMPARE(updated[3], bars[3]);
    QVERIFY(text().contains(QStringLiteral("39 dB-Hz")));
    QVERIFY(scene.window.waitForPolish());
    clickItem(bars[4]);
    QVERIFY2(text().contains(QStringLiteral("Use unknown")), qPrintable(text()));
    QCOMPARE(scene.map->property("clicks").toInt(), 1);
    scene.publish(singleObservation());
    QVERIFY(!plot->isVisible());
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 1);
    QVERIFY(!text().contains(QStringLiteral("Galileo")));
    scene.publish(report);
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
    QVERIFY2(scene.showSatellites(), qPrintable(scene.engine.lastError()));
    auto* view = scene.view;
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
    auto* facts = scene.harness.receiver.facts();
    QCOMPARE(facts->numSatellites()->rawValue().toInt(), 6);
    QCOMPARE(facts->numSatellitesUsed()->rawValue().toInt(), 3);
    clickItem(chips[2]);
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 1);
    scene.publish(singleObservation());
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 1);
    scene.publish(observations());
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 6);
}

UT_REGISTER_TEST(GPSSatelliteViewTest)
