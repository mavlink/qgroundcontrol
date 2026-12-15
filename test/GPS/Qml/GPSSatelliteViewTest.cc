#include "GPSSatelliteViewTest.h"

#include <cmath>

#include <QtQuick/QQuickItem>
#include <QtQuickTest/quicktest.h>
#include <QtTest/QSignalSpy>

#include "GPSReceiverFactGroup.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"
#include "Support/GPSQmlTestHelpers.h"

using namespace GPSTest;

namespace {

using Use = GPSSatellite::Use;

QList<QQuickItem*> visibleItems(QQuickItem* root, const char* name)
{
    return findItems(root, [name](QQuickItem* item) { return item->isVisible() && item->objectName() == QLatin1StringView(name); });
}

void checkBounds(QQuickItem* panel, const char* name)
{
    const auto items = visibleItems(panel, name);
    QVERIFY(!items.isEmpty());
    for (const auto* item : items) {
        const auto bounds = item->mapRectToItem(panel, item->boundingRect());
        QVERIFY2(bounds.width() > 0 && bounds.height() > 0 && bounds.left() >= -1 && bounds.right() <= panel->width() + 1, name);
    }
}

void clickItem(QQuickItem* item)
{
    QTest::mouseClick(item->window(), Qt::LeftButton, Qt::NoModifier, item->mapToScene(item->boundingRect().center()).toPoint());
}

void checkKeyboard(QQuickItem* view)
{
    auto* window = view->window();
    auto* usedOnly = view->findChild<QQuickItem*>(QStringLiteral("gpsSatellitesUsedOnly"));
    auto* details = view->findChild<QQuickItem*>(QStringLiteral("gpsSatelliteDetails"));
    const auto bars = visibleItems(view, "gpsSatelliteBar");
    QVERIFY(usedOnly && details);
    QCOMPARE(bars.size(), 6);
    usedOnly->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_Tab);
    QVERIFY(bars[0]->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Right);
    QVERIFY(bars[1]->hasActiveFocus());
    QTest::keyClick(window, Qt::Key_Space);
    QVERIFY(details->property("text").toString().contains(QStringLiteral("GPS 5")));
    QVERIFY(bars[1]->property("highlighted").toBool());
    QTest::keyClick(window, Qt::Key_Left);
    QTest::keyClick(window, Qt::Key_Return);
    QVERIFY(details->property("text").toString().contains(QStringLiteral("GPS 2")));
    QTest::keyClick(window, Qt::Key_Enter);
    QVERIFY(!bars[0]->property("highlighted").toBool());
    QTest::keyClick(window, Qt::Key_Right);
    QTest::keyClick(window, Qt::Key_Backtab);
    QVERIFY(usedOnly->hasActiveFocus());
}

void checkFilters(QQuickItem* view)
{
    const auto chips = visibleItems(view, "gpsConstellationCount");
    QCOMPARE(chips.size(), 4);
    auto* usedOnly = view->findChild<QQuickItem*>(QStringLiteral("gpsSatellitesUsedOnly"));
    QVERIFY(usedOnly && usedOnly->isVisible());
    const auto check = [view](int bars, int markers) {
        QVERIFY(QQuickTest::qWaitForPolish(view->window(), TestTimeout::mediumMs()));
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
}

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
    ScriptedGPSReceiver harness;
    QVERIFY(connectOverTcp(harness.receiver));
    auto* worker = harness.workers.current();
    worker->ready();
    QmlWindowFixture window(width, 880);
    QmlEngine engine;
    // The Fly View map handles clicks that pass through its drawer.
    auto map = engine.create(QByteArray("import QtQuick\nItem { id: map; anchors.fill: parent; property int clicks: 0; TapHandler { onTapped: ++map.clicks } }"),
                             {{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())}});
    QVERIFY2(map, qPrintable(engine.lastError()));
    auto status = engine.create(
        sourceQmlUrl(QStringLiteral("GPS/Qml/GPSReceiverStatus.qml")), {{QStringLiteral("receiver"), QVariant::fromValue(&harness.receiver)}, {QStringLiteral("width"), width}});
    QVERIFY2(status, qPrintable(engine.lastError()));
    auto* panel = qobject_cast<QQuickItem*>(status.get());
    QVERIFY(panel && window.show(panel));
    // Verify the map receives a tap outside the panel.
    QTest::mouseClick(window.window(), Qt::LeftButton, Qt::NoModifier, QPoint(width / 2, window.window()->height() - 10));
    QCOMPARE(map->property("clicks").toInt(), 1);
    auto* view = panel->findChild<QQuickItem*>(QStringLiteral("gpsSatelliteView"));
    QVERIFY(view && !view->isVisible());
    worker->satellites({.used = 8});
    QVERIFY(!view->isVisible());

    GPSSatelliteReport report{
        .inView = 6,
        .used = 3,
        .constellations = {{GPSConstellation::GPS, 3, 2}, {GPSConstellation::GLONASS, 1, 1}, {GPSConstellation::Galileo, 1, {}}, {GPSConstellation::SBAS, 1, 0}},
        .satellites = {{GPSConstellation::GPS, 2, 0, 90, true, 44, Use::Used},
                       {GPSConstellation::GPS, 5, 0, 0, true, 50, Use::Used},
                       {GPSConstellation::GPS, 12, 0, 0, false, 0, Use::Unused},
                       {GPSConstellation::GLONASS, 7, 90, 0, true, 40, Use::Used},
                       {GPSConstellation::Galileo, 11, 270, 30, true, 25},
                       {GPSConstellation::SBAS, 136, 194, -4, true, 35, Use::Unused}}};
    QSignalSpy totals(harness.receiver.facts()->numSatellitesUsed(), &Fact::valueChanged);
    worker->satellites(report);
    QCOMPARE(totals.size(), 1);
    QVERIFY(QQuickTest::qWaitForPolish(window.window(), TestTimeout::mediumMs()));
    QVERIFY(view->isVisible());
    verifyLabelFits(panel, QStringLiteral("GPS 2/3"), width);
    verifyLabelFits(panel, QStringLiteral("Galileo –/1"), width);
    verifyLabelFits(panel, QStringLiteral("SBAS 0/1"), width);
    auto* toggle = view->findChild<QQuickItem*>(QStringLiteral("gpsSatelliteViewToggle"));
    QVERIFY(toggle && toggle->isVisible());
    QVERIFY(!view->findChild<QQuickItem*>(QStringLiteral("gpsSkyPlot")));
    clickItem(toggle);
    QVERIFY(QQuickTest::qWaitForPolish(window.window(), TestTimeout::mediumMs()));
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
    checkKeyboard(view);

    const auto bars = visibleItems(view, "gpsSatelliteBar");
    QCOMPARE(bars.size(), 6);
    const auto levels = visibleItems(view, "gpsSatelliteBarLevel");
    QCOMPARE(levels.size(), 6);
    QVERIFY(std::abs(levels[1]->height() - 2 * levels[4]->height()) < 1);
    QCOMPARE(levels[2]->height(), 0);
    checkBounds(view, "gpsConstellationCount");
    checkBounds(view, "gpsSatelliteBar");
    checkBounds(view, "gpsSkyPlotSatellite");
    clickItem(markers[2]);
    auto* details = view->findChild<QQuickItem*>(QStringLiteral("gpsSatelliteDetails"));
    QVERIFY(details);
    const auto text = [details] { return details->property("text").toString(); };
    QVERIFY2(text().contains(QStringLiteral("GLONASS 7")), qPrintable(text()));
    QVERIFY(text().contains(QStringLiteral("90°")));
    QVERIFY(bars[3]->property("highlighted").toBool());
    report.satellites[3].signalDbHz = 39;
    worker->satellites(report);
    const auto updated = visibleItems(view, "gpsSatelliteBar");
    QCOMPARE(updated.size(), bars.size());
    QCOMPARE(updated[3], bars[3]);
    QVERIFY(text().contains(QStringLiteral("39 dB-Hz")));
    QVERIFY(QQuickTest::qWaitForPolish(window.window(), TestTimeout::mediumMs()));
    clickItem(bars[4]);
    QVERIFY2(text().contains(QStringLiteral("Use unknown")), qPrintable(text()));
    QCOMPARE(map->property("clicks").toInt(), 1);
    const auto full = report;
    report.satellites = {report.satellites[2]};
    report.constellations = {{GPSConstellation::GPS, 1, 0}};
    report.inView = 1;
    report.used = 0;
    worker->satellites(report);
    QVERIFY(!plot->isVisible());
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 1);
    QVERIFY(!text().contains(QStringLiteral("Galileo")));
    worker->satellites(full);
    QVERIFY(QQuickTest::qWaitForPolish(window.window(), TestTimeout::mediumMs()));
    QCOMPARE(text(), QStringLiteral("Select a satellite for details."));
    checkFilters(view);
    QCOMPARE(map->property("clicks").toInt(), 1);
    QCOMPARE(harness.receiver.facts()->numSatellites()->rawValue().toInt(), 6);
    QCOMPARE(harness.receiver.facts()->numSatellitesUsed()->rawValue().toInt(), 3);
    const auto chips = visibleItems(view, "gpsConstellationCount");
    QCOMPARE(chips.size(), 4);
    clickItem(chips[2]);
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 1);
    worker->satellites(report);
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 1);
    worker->satellites(full);
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 6);
    clickItem(toggle);
    QVERIFY(visibleItems(view, "gpsSatelliteBar").isEmpty());
    harness.receiver.disconnectReceiver();
    QVERIFY(!view->isVisible());
    QVERIFY(harness.receiver.facts()->satellites().isEmpty());
    QVERIFY(harness.receiver.facts()->constellations().isEmpty());
}

void GPSSatelliteViewTest::_fullSky()
{
    ScriptedGPSReceiver harness;
    QVERIFY(connectOverTcp(harness.receiver));
    harness.workers.current()->ready();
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
    harness.workers.current()->satellites(report);
    QmlWindowFixture window(780, 780);
    QmlEngine engine;
    auto drawer = engine.create(QByteArray("import QtQuick\nFlickable { width: 780; height: 320; clip: true; contentHeight: contentItem.childrenRect.height }"));
    auto* viewport = qobject_cast<QQuickItem*>(drawer.get());
    QVERIFY2(viewport, qPrintable(engine.lastError()));
    auto charts = engine.create(
        sourceQmlUrl(QStringLiteral("GPS/Qml/GPSSatelliteView.qml")), {{QStringLiteral("facts"), QVariant::fromValue(harness.receiver.facts())}, {QStringLiteral("width"), 780}});
    QVERIFY2(charts, qPrintable(engine.lastError()));
    auto* view = qobject_cast<QQuickItem*>(charts.get());
    QVERIFY(view);
    view->setParentItem(viewport->property("contentItem").value<QQuickItem*>());
    QVERIFY(window.show(viewport));
    auto* toggle = view->findChild<QQuickItem*>(QStringLiteral("gpsSatelliteViewToggle"));
    QVERIFY(toggle && toggle->setProperty("checked", true));
    for (int width : {780, 200}) {
        view->setWidth(width);
        QVERIFY(QQuickTest::qWaitForPolish(window.window(), TestTimeout::mediumMs()));
        QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 128);
        checkBounds(view, "gpsConstellationCount");
        checkBounds(view, "gpsSatelliteBar");
        checkBounds(view, "gpsSkyPlotSatellite");
    }
    // In the narrow drawer a wrapped description pushes the focused row down.
    auto* usedOnly = view->findChild<QQuickItem*>(QStringLiteral("gpsSatellitesUsedOnly"));
    QVERIFY(usedOnly);
    usedOnly->forceActiveFocus();
    QTest::keyClick(window.window(), Qt::Key_Tab);
    auto* first = window.window()->activeFocusItem();
    QVERIFY(first && first->objectName() == QStringLiteral("gpsSatelliteBar"));
    QTest::keyClick(window.window(), Qt::Key_Down);
    auto* next = window.window()->activeFocusItem();
    QVERIFY(next && next->y() > first->y());
    QCOMPARE(next->x(), first->x());
    const auto bottom = [next, viewport]() { return next->mapRectToItem(viewport, next->boundingRect()).bottom(); };
    QVERIFY(bottom() <= viewport->height() + 1);
    QTest::keyClick(window.window(), Qt::Key_Return);
    QVERIFY(QQuickTest::qWaitForPolish(window.window(), TestTimeout::mediumMs()));
    QTRY_VERIFY_WITH_TIMEOUT(bottom() <= viewport->height() + 1, TestTimeout::shortMs());
    QTest::keyClick(window.window(), Qt::Key_Up);
    QVERIFY(first->hasActiveFocus());
    usedOnly->forceActiveFocus();
    viewport->setProperty("contentY", 0);
    auto* notice = view->findChild<QQuickItem*>(QStringLiteral("gpsSatelliteDetailLimit"));
    QVERIFY(notice && !notice->isVisible());
    // The two satellites used in the fix both fall beyond the initial chart limit.
    report.constellations.append({GPSConstellation::SBAS, 2, 2});
    report.satellites.append({GPSConstellation::SBAS, 120, 10, 40, true, 34, Use::Used});
    report.satellites.append({GPSConstellation::SBAS, 121, 90, 60, true, 37, Use::Used});
    report.used = 2;
    report.inView = *report.inView + 2;
    harness.workers.current()->satellites(report);
    QVERIFY(QQuickTest::qWaitForPolish(window.window(), TestTimeout::mediumMs()));
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 128);
    QCOMPARE(visibleItems(view, "gpsSkyPlotSatellite").size(), 128);
    verifyLabelFits(view, QStringLiteral("Showing the first 128 of 130 satellites."), view->width());
    clickItem(usedOnly);
    QVERIFY(QQuickTest::qWaitForPolish(window.window(), TestTimeout::mediumMs()));
    QVERIFY(!notice->isVisible());
    const auto filtered = visibleItems(view, "gpsSatelliteBar");
    QCOMPARE(filtered.size(), 2);
    QCOMPARE(filtered.first()->property("code").toString(), QStringLiteral("S120"));
    QCOMPARE(visibleItems(view, "gpsSkyPlotSatellite").size(), 2);
    verifyLabelFits(view, QStringLiteral("Filter matches 2 of 130."), view->width());
    clickItem(usedOnly);
    const auto chips = visibleItems(view, "gpsConstellationCount");
    QCOMPARE(chips.size(), 5);
    clickItem(chips.last());
    QVERIFY(QQuickTest::qWaitForPolish(window.window(), TestTimeout::mediumMs()));
    QCOMPARE(visibleItems(view, "gpsSatelliteBar").size(), 2);
    verifyLabelFits(view, QStringLiteral("Filter matches 2 of 130."), view->width());
    QCOMPARE(harness.receiver.facts()->numSatellites()->rawValue().toInt(), 130);
}

UT_REGISTER_TEST(GPSSatelliteViewTest, TestLabel::Unit)
