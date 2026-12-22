#include "GPSSatelliteChartsTest.h"

#include <initializer_list>

#include <QtQuick/QQuickItem>

#include "GPSReceiverFactGroup.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"
#include "Support/GPSQmlTestHelpers.h"

using namespace GPSTest;

namespace {

using Use = GPSSatellite::Use;

GPSSatelliteReport fullSky()
{
    GPSSatelliteReport report;
    for (const auto system : {GPSConstellation::GPS, GPSConstellation::GLONASS, GPSConstellation::Galileo, GPSConstellation::BeiDou}) {
        report.constellations.append({system, 32, 0});
        for (uint16_t id = 1; id <= 32; ++id) {
            GPSSatellite satellite{.constellation = system, .id = id, .signalDbHz = static_cast<uint8_t>(id + 15), .use = Use::Unused};
            satellite.setDirection(id * 2, (id * 67 + static_cast<int>(system) * 90) % 360);
            report.satellites.append(satellite);
        }
    }
    report.inView = report.satellites.size();
    report.used = 0;
    return report;
}

GPSSatelliteReport gpsReport(std::initializer_list<uint16_t> ids)
{
    const auto count = static_cast<int>(ids.size());
    GPSSatelliteReport report{.inView = count, .used = count, .constellations = {{GPSConstellation::GPS, count, count}}};
    for (const auto id : ids) {
        report.satellites.append({GPSConstellation::GPS, id, 90, 45, true, 38, Use::Used});
    }
    return report;
}

struct SatelliteDrawer
{
    ScriptedGPSReceiver harness;
    QmlWindowFixture window{780, 780};
    QmlEngine engine;
    std::unique_ptr<QObject> drawer;
    std::unique_ptr<QObject> charts;
    QQuickItem* viewport = nullptr;
    QQuickItem* view = nullptr;
    QQuickItem* usedOnly = nullptr;

    bool open(const GPSSatelliteReport& report, int width = 200)
    {
        if (!connectOverTcp(harness.receiver)) {
            return false;
        }
        harness.workers.current()->ready();
        harness.workers.current()->satellites(report);
        drawer = engine.create(QByteArray("import QtQuick\nFlickable { width: 780; height: 320; clip: true; contentHeight: contentItem.childrenRect.height }"));
        viewport = qobject_cast<QQuickItem*>(drawer.get());
        if (!viewport) {
            return false;
        }
        charts = engine.create(sourceQmlUrl(QStringLiteral("GPS/Qml/Satellites/GPSSatelliteView.qml")),
                               {{QStringLiteral("facts"), QVariant::fromValue(harness.receiver.facts())}, {QStringLiteral("width"), width}});
        view = qobject_cast<QQuickItem*>(charts.get());
        if (!view) {
            return false;
        }
        view->setParentItem(viewport->property("contentItem").value<QQuickItem*>());
        auto* toggle = view->findChild<QQuickItem*>(QStringLiteral("gpsSatelliteViewToggle"));
        if (!window.show(viewport) || !toggle || !toggle->setProperty("checked", true) || !window.waitForPolish()) {
            return false;
        }
        usedOnly = view->findChild<QQuickItem*>(QStringLiteral("gpsSatellitesUsedOnly"));
        return usedOnly && usedOnly->isVisible();
    }

    void key(Qt::Key key) { QTest::keyClick(window.window(), key); }
};

}  // namespace

void GPSSatelliteChartsTest::_keyboard()
{
    SatelliteDrawer scene;
    QVERIFY2(scene.open(gpsReport({2, 5, 12})), qPrintable(scene.engine.lastError()));
    auto* view = scene.view;
    auto* usedOnly = scene.usedOnly;
    auto* details = view->findChild<QQuickItem*>(QStringLiteral("gpsSatelliteDetails"));
    const auto bars = visibleItems(view, "gpsSatelliteBar");
    QVERIFY(usedOnly && details);
    QCOMPARE(bars.size(), 3);
    usedOnly->forceActiveFocus();
    scene.key(Qt::Key_Tab);
    QVERIFY(bars[0]->hasActiveFocus());
    scene.key(Qt::Key_Right);
    QVERIFY(bars[1]->hasActiveFocus());
    scene.key(Qt::Key_Space);
    QVERIFY(details->property("text").toString().contains(QStringLiteral("GPS 5")));
    QVERIFY(bars[1]->property("highlighted").toBool());
    scene.key(Qt::Key_Left);
    scene.key(Qt::Key_Return);
    QVERIFY(details->property("text").toString().contains(QStringLiteral("GPS 2")));
    scene.key(Qt::Key_Enter);
    QVERIFY(!bars[0]->property("highlighted").toBool());
    scene.key(Qt::Key_Right);
    scene.key(Qt::Key_Backtab);
    QVERIFY(usedOnly->hasActiveFocus());
}

void GPSSatelliteChartsTest::_selectionFollowsSatellite()
{
    SatelliteDrawer scene;
    QVERIFY2(scene.open(gpsReport({2, 5, 12})), qPrintable(scene.engine.lastError()));
    auto* details = scene.view->findChild<QQuickItem*>(QStringLiteral("gpsSatelliteDetails"));
    QVERIFY(details);
    scene.usedOnly->forceActiveFocus();
    scene.key(Qt::Key_Tab);
    scene.key(Qt::Key_Right);
    scene.key(Qt::Key_Space);

    const auto update = [&](std::initializer_list<uint16_t> ids, int index) {
        scene.harness.workers.current()->satellites(gpsReport(ids));
        QVERIFY(scene.window.waitForPolish());
        const auto bars = visibleItems(scene.view, "gpsSatelliteBar");
        const auto markers = visibleItems(scene.view, "gpsSkyPlotSatellite");
        QCOMPARE(bars.size(), ids.size());
        QCOMPARE(markers.size(), bars.size());
        QVERIFY(details->property("text").toString().contains(QStringLiteral("GPS 5")));
        QCOMPARE(bars[index]->property("code").toString(), QStringLiteral("G05"));
        QVERIFY(bars[index]->property("highlighted").toBool());
        QVERIFY(markers[index]->property("highlighted").toBool());
        QTRY_VERIFY_WITH_TIMEOUT(bars[index]->hasActiveFocus(), TestTimeout::shortMs());
    };
    update({1, 2, 5, 12}, 2);
    update({12, 1, 2, 5}, 3);
    update({5, 12}, 0);

    // Moving the cursor away from a selection keeps the two identities independent.
    scene.key(Qt::Key_Right);
    scene.harness.workers.current()->satellites(gpsReport({12, 5}));
    QVERIFY(scene.window.waitForPolish());
    const auto reordered = visibleItems(scene.view, "gpsSatelliteBar");
    QCOMPARE(reordered.size(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(reordered.first()->hasActiveFocus(), TestTimeout::shortMs());
    QVERIFY(reordered.last()->property("highlighted").toBool());

    scene.harness.workers.current()->satellites(gpsReport({12}));
    QVERIFY(scene.window.waitForPolish());
    QCOMPARE(details->property("text").toString(), QStringLiteral("Select a satellite for details."));
    const auto remaining = visibleItems(scene.view, "gpsSatelliteBar");
    QCOMPARE(remaining.size(), 1);
    QVERIFY(remaining.first()->hasActiveFocus());
    QVERIFY(!remaining.first()->property("highlighted").toBool());

    // Returning observations must not resurrect a selection or steal focus from the filters.
    scene.usedOnly->forceActiveFocus();
    scene.harness.workers.current()->satellites(gpsReport({5, 12}));
    QVERIFY(scene.window.waitForPolish());
    QVERIFY(scene.usedOnly->hasActiveFocus());
    QCOMPARE(details->property("text").toString(), QStringLiteral("Select a satellite for details."));
}

void GPSSatelliteChartsTest::_fullSkyLayout_data()
{
    QTest::addColumn<int>("width");
    QTest::newRow("settings") << 780;
    QTest::newRow("drawer") << 200;
}

void GPSSatelliteChartsTest::_fullSkyLayout()
{
    QFETCH(int, width);
    SatelliteDrawer scene;
    QVERIFY2(scene.open(fullSky(), width), qPrintable(scene.engine.lastError()));
    QCOMPARE(visibleItems(scene.view, "gpsSatelliteBar").size(), 128);
    verifyItemsFit(scene.view, "gpsConstellationCount");
    verifyItemsFit(scene.view, "gpsSatelliteBar");
    verifyItemsFit(scene.view, "gpsSkyPlotSatellite");
}

void GPSSatelliteChartsTest::_onlyPlottedSatellitesAffectSpacing()
{
    auto report = fullSky();
    SatelliteDrawer scene;
    QVERIFY2(scene.open(report), qPrintable(scene.engine.lastError()));
    QCOMPARE(visibleItems(scene.view, "gpsSkyPlotSatellite").size(), 128);
    for (qsizetype index = 2; index < report.satellites.size(); ++index) {
        auto& satellite = report.satellites[index];
        if (index % 2) {
            satellite.directionKnown = false;
        } else {
            satellite.setDirection(-5, 90);
        }
    }
    scene.harness.workers.current()->satellites(report);
    QVERIFY(scene.window.waitForPolish());
    QCOMPARE(visibleItems(scene.view, "gpsSatelliteBar").size(), 128);
    const auto markers = visibleItems(scene.view, "gpsSkyPlotSatellite");
    QCOMPARE(markers.size(), 2);
    const qreal width = markers.first()->width();
    verifyLabelFits(markers.first(), QStringLiteral("1"), width);

    scene.harness.workers.current()->satellites(gpsReport({1, 2}));
    QVERIFY(scene.window.waitForPolish());
    const auto pair = visibleItems(scene.view, "gpsSkyPlotSatellite");
    QCOMPARE(pair.size(), 2);
    QCOMPARE(width, pair.first()->width());
}

void GPSSatelliteChartsTest::_scrollFocusedRow()
{
    SatelliteDrawer scene;
    QVERIFY2(scene.open(fullSky()), qPrintable(scene.engine.lastError()));
    auto* viewport = scene.viewport;
    scene.usedOnly->forceActiveFocus();
    scene.key(Qt::Key_Tab);
    auto* first = scene.window.window()->activeFocusItem();
    QVERIFY(first && first->objectName() == QStringLiteral("gpsSatelliteBar"));
    scene.key(Qt::Key_Down);
    auto* next = scene.window.window()->activeFocusItem();
    QVERIFY(next && next->y() > first->y());
    QCOMPARE(next->x(), first->x());
    const auto bottom = [next, viewport]() { return next->mapRectToItem(viewport, next->boundingRect()).bottom(); };
    QVERIFY(bottom() <= viewport->height() + 1);
    scene.key(Qt::Key_Return);
    QVERIFY(scene.window.waitForPolish());
    QTRY_VERIFY_WITH_TIMEOUT(bottom() <= viewport->height() + 1, TestTimeout::shortMs());
    scene.key(Qt::Key_Up);
    QVERIFY(first->hasActiveFocus());
}

void GPSSatelliteChartsTest::_chartLimit()
{
    SatelliteDrawer scene;
    auto report = fullSky();
    QVERIFY2(scene.open(report), qPrintable(scene.engine.lastError()));
    auto* view = scene.view;
    auto* notice = view->findChild<QQuickItem*>(QStringLiteral("gpsSatelliteDetailLimit"));
    QVERIFY(notice && !notice->isVisible());
    // The two satellites used in the fix both fall beyond the initial chart limit.
    report.constellations.append({GPSConstellation::SBAS, 2, 2});
    report.satellites.append({GPSConstellation::SBAS, 120, 10, 40, true, 34, Use::Used});
    report.satellites.append({GPSConstellation::SBAS, 121, 90, 60, true, 37, Use::Used});
    report.used = 2;
    report.inView = *report.inView + 2;
    scene.harness.workers.current()->satellites(report);
    QVERIFY(scene.window.waitForPolish());
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 128);
    QCOMPARE(visibleItems(view, "gpsSkyPlotSatellite").size(), 128);
    verifyLabelFits(view, QStringLiteral("Showing the first 128 of 130 satellites."), view->width());
    clickItem(scene.usedOnly);
    QVERIFY(scene.window.waitForPolish());
    QVERIFY(!notice->isVisible());
    const auto filtered = visibleItems(view, "gpsSatelliteBar");
    QCOMPARE(filtered.size(), 2);
    QCOMPARE(filtered.first()->property("code").toString(), QStringLiteral("S120"));
    QCOMPARE(visibleItems(view, "gpsSkyPlotSatellite").size(), 2);
    verifyLabelFits(view, QStringLiteral("Filter matches 2 of 130."), view->width());
    clickItem(scene.usedOnly);
    const auto chips = visibleItems(view, "gpsConstellationCount");
    QCOMPARE(chips.size(), 5);
    clickItem(chips.last());
    QVERIFY(scene.window.waitForPolish());
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 2);
    verifyLabelFits(view, QStringLiteral("Filter matches 2 of 130."), view->width());
    QCOMPARE(scene.harness.receiver.facts()->numSatellites()->rawValue().toInt(), 130);
}

UT_REGISTER_TEST(GPSSatelliteChartsTest, TestLabel::Unit)
