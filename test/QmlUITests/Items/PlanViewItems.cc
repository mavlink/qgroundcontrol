#include "PlanViewItems.h"

#include <QtPositioning/QGeoCoordinate>
#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

#include "GeoMapCamera.h"
#include "MissionController.h"
#include "PlanMasterController.h"
#include "UnitTestBase.h"

PlanViewItems::GeoMap PlanViewItems::geoMap() const
{
    GeoMap geoMap;
    geoMap.map = visibleItem(QStringLiteral("planView_map"), TestTimeout::longMs());
    if (geoMap.map) {
        geoMap.camera = geoMap.map->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
    }
    if (!geoMap.camera) {
        QTest::qFail(geoMap.map ? "Plan view has no GeoMapCamera" : "planView_map not visible", __FILE__, __LINE__);
    }
    return geoMap;
}

void PlanViewItems::centerMap() const
{
    const QPointer<QQuickItem> map = visibleItem(QStringLiteral("planView_map"));
    QVERIFY2(map, "planView_map not found");
    const QGeoCoordinate center(47.397742, 8.545594);
    constexpr double zoomLevel = 15.0;
    map->setProperty("center", QVariant::fromValue(center));
    map->setProperty("zoomLevel", zoomLevel);
    const auto settled = [&] {
        if (!map) {
            return false;
        }
        // The map re-centers on its settings binding while it first gets a size, so keep asking
        map->setProperty("center", QVariant::fromValue(center));
        const QGeoCoordinate current = map->property("center").value<QGeoCoordinate>();
        return current.isValid() && (current.distanceTo(center) < 1.0) && qFuzzyCompare(map->property("zoomLevel").toDouble(), zoomLevel);
    };
    QVERIFY2(UnitTestBase::waitForCondition(settled, TestTimeout::mediumMs(), u"map centered"), "Map did not settle on the requested center and zoom");
}

void PlanViewItems::clickMap(qreal fractionX, qreal fractionY) const
{
    QVERIFY2(clickItemFraction(QStringLiteral("planView_map"), fractionX, fractionY), "Failed to click planView_map");
}

void PlanViewItems::setHome() const
{
    QVERIFY_NO_FAILURE(clickMap(0.4, 0.5));
    const auto homeSet = [this] {
        const MissionController* const controller = missionController();
        return controller && controller->homePositionSet();
    };
    QVERIFY2(UnitTestBase::waitForCondition(homeSet, TestTimeout::mediumMs(), u"home position set"), "Map click on the Plan tab did not set home");
}

bool PlanViewItems::selectTab(const QString& tab) const
{
    if (currentTab() == tab) {
        return true;
    }
    return clickButton(QStringLiteral("planPanel_tab_") + tab) &&
        UnitTestBase::waitForCondition([&] { return currentTab() == tab; }, TestTimeout::mediumMs(), QStringLiteral("current tab %1").arg(tab));
}

QString PlanViewItems::currentTab() const
{
    const QQuickItem* const panel = visibleItem(QStringLiteral("planPanel"), 0);
    return panel ? panel->property("currentTab").toString() : QString();
}

QQuickItem* PlanViewItems::view() const
{
    return visibleItem(QStringLiteral("mainView_plan"));
}

PlanMasterController* PlanViewItems::planMasterController() const
{
    const QQuickItem* const planView = findItem(_rootItem, QStringLiteral("mainView_plan"));
    return planView ? qvariant_cast<PlanMasterController*>(planView->property("_planMasterController")) : nullptr;
}

MissionController* PlanViewItems::missionController() const
{
    PlanMasterController* const master = planMasterController();
    return master ? master->missionController() : nullptr;
}
