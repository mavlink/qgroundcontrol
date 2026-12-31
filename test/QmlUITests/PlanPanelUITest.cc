#include "PlanPanelUITest.h"

#include <QtCore/QMetaObject>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QSize>
#include <QtCore/QVariant>
#include <QtCore/QVariantList>
#include <QtCore/QtNumeric>
#include <QtPositioning/QGeoCoordinate>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "CameraCalc.h"
#include "Fact.h"
#include "GeoFenceController.h"
#include "GeoMapCamera.h"
#include "MissionController.h"
#include "MockLink.h"
#include "PlanMasterController.h"
#include "QGCFenceCircle.h"
#include "QGCFileDialogController.h"
#include "QGCMAVLink.h"
#include "QGCMapPolygon.h"
#include "QGroundControlQmlGlobal.h"
#include "QmlObjectListModel.h"
#include "RallyPointController.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"
#include "TransectStyleComplexItem.h"
#include "Vehicle.h"
#include "VisualMissionItem.h"

UT_REGISTER_TEST(PlanPanelUITest)

namespace {

using PlanPanelUI::enterInvalidValue;
using PlanPanelUI::findFactTextField;
using PlanPanelUI::kInspectorTitle;
using PlanPanelUI::kTakeoffButton;
using PlanPanelUI::kWaypointButton;
using PlanPanelUI::mapScreenPoint;
using PlanPanelUI::restoreValidValue;
using PlanPanelUI::setSquareArea;
using PlanPanelUI::tabObjectName;

constexpr int kPanelLayerPlan = 0;
constexpr int kPanelLayerMission = 1;
constexpr int kPanelLayerFence = 2;
constexpr int kPanelLayerRally = 3;

const char* kListInspector = "planPanel_listInspector";
const char* kMissionList = "planPanel_missionList";
const char* kInspectorLoader = "planPanel_inspectorLoader";
const char* kInspectorBack = "planPanel_inspectorBack";
const char* kInspectorPrevious = "planPanel_inspectorPrevious";
const char* kInspectorNext = "planPanel_inspectorNext";
const char* kInspectorDelete = "planPanel_inspectorDelete";
const char* kInspectorMenu = "planPanel_inspectorMenu";
const char* kTemplatesColumn = "planPanel_templatesColumn";
const char* kHomeStatus = "planPanel_homeStatus";
const char* kStatusHint = "planToolbar_statusHint";

QString pageObjectName(const QString& tab)
{
    return QStringLiteral("planPanel_page_") + tab;
}

QString rowObjectName(int sequenceNumber)
{
    return QStringLiteral("planPanel_missionRow_") + QString::number(sequenceNumber);
}

bool currentRowInView(const QQuickItem* list)
{
    const QQuickItem* const row = list->property("currentItem").value<QQuickItem*>();
    const qreal top = row ? row->y() - list->property("contentY").toReal() : -1;
    return row && (top >= -1) && (top + row->height() <= list->height() + 1);
}

}  // namespace

int PlanPanelUITest::_editingLayer()
{
    const QQuickItem* const view = planView().view();
    return view ? view->property("_editingLayer").toInt() : -1;
}

QString PlanPanelUITest::_layoutMode()
{
    QQuickItem* const listInspector = findItem(_rootItem, QLatin1String(kListInspector));
    return listInspector ? listInspector->property("layoutMode").toString() : QString();
}

QString PlanPanelUITest::_tabStyle()
{
    QQuickItem* const tabBar = findItem(_rootItem, QStringLiteral("planPanel_tabBar"));
    return tabBar ? tabBar->property("style").toString() : QString();
}

void PlanPanelUITest::_testEmptyPlanStartsOnPlanTab()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QCOMPARE(planView().currentTab(), QStringLiteral("plan"));
    QVERIFY2(waitForCondition([&] { return _editingLayer() == kPanelLayerPlan; }, TestTimeout::mediumMs(), QStringLiteral("plan layer")),
             "Empty plan did not start on the plan editing layer");
    verifyVisibility(QString::fromLatin1(kTakeoffButton), false, QStringLiteral("tool strip hidden off the Mission tab"));
    for (const QString& tab : {QStringLiteral("plan"), QStringLiteral("mission"), QStringLiteral("fence"), QStringLiteral("rally")}) {
        verifyVisibility(QStringLiteral("planPanel_tabBadge_") + tab, false, QStringLiteral("no warning badge on %1 for an empty plan").arg(tab));
    }
    QVERIFY_NO_FAILURE();

    // Templates need a home position, and a map click on the Plan tab sets it
    verifyVisibility(QLatin1String(kTemplatesColumn), true, QStringLiteral("templates shown for an empty plan"));
    QVERIFY_NO_FAILURE(verifyEnabled(QLatin1String(kTemplatesColumn), false, QStringLiteral("templates before home")));

    QVERIFY_NO_FAILURE(planView().clickMap(0.4, 0.5));
    QVERIFY2(waitForCondition(
                 [&] {
                     MissionController* const controller = planView().missionController();
                     return controller && controller->homePositionSet();
                 },
                 TestTimeout::mediumMs(), QStringLiteral("home position set")),
             "Map click on the Plan tab did not set home");
    verifyEnabled(QLatin1String(kTemplatesColumn), true, QStringLiteral("templates after home"));
    QVERIFY2(waitForCondition(
                 [&] {
                     QQuickItem* const status = findVisibleItem(_rootItem, QLatin1String(kHomeStatus), 0);
                     return status && status->property("text").toString().startsWith(QStringLiteral("Set"));
                 },
                 TestTimeout::mediumMs(), QStringLiteral("home status")),
             "Plan tab did not report the home position as set");

    // A failed terrain lookup leaves the planned home altitude for the user to enter
    verifyVisibility(QStringLiteral("planPanel_homeAltitude"), false, QStringLiteral("no altitude field by default"));
    QObject* const settingsItem = planView().missionController()->visualItems()->get(0);
    QVERIFY(settingsItem);
    QVERIFY(QMetaObject::invokeMethod(settingsItem, "_terrainHeightsReceived", Q_ARG(TerrainHeights, TerrainHeights())));
    verifyVisibility(QStringLiteral("planPanel_homeAltitude"), true, QStringLiteral("altitude field after a failed terrain query"));
    QCOMPARE(planView().currentTab(), QStringLiteral("plan"));
    QVERIFY_NO_FAILURE();

    // An invalid Plan tab field blocks creating a plan from a template, which would switch to Mission
    QObject* const homeAltitude = findItem(_rootItem, QStringLiteral("planPanel_homeAltitude"));
    QVERIFY(homeAltitude);
    const QVariant validHomeAltitude = homeAltitude->property("fact").value<QObject*>()->property("valueString");
    QVERIFY2(enterInvalidValue(homeAltitude), "Non-numeric home altitude was accepted");
    const int itemCount = planView().missionController()->visualItems()->count();
    QVERIFY2(clickButton(QStringLiteral("planCreator_Survey")), "Failed to click the Survey template");
    QCOMPARE(planView().missionController()->visualItems()->count(), itemCount);
    QCOMPARE(planView().currentTab(), QStringLiteral("plan"));
    QVERIFY(restoreValidValue(homeAltitude, validHomeAltitude));

    Vehicle* const vehicle = planView().planMasterController()->managerVehicle();
    QGeoCoordinate vehicleHome = planView().missionController()->plannedHomePosition();
    vehicleHome.setAltitude(488.0);
    vehicle->_setHomePosition(vehicleHome);
    vehicle->_setUnderway(true);
    QVERIFY(QMetaObject::invokeMethod(settingsItem, "_terrainHeightsReceived", Q_ARG(TerrainHeights, TerrainHeights())));
    QVERIFY(settingsItem->property("terrainQueryFailed").toBool());
    verifyVisibility(QStringLiteral("planPanel_homeAltitude"), false, QStringLiteral("vehicle home altitude is not editable"));
    QObject* const altitudeFact = settingsItem->property("plannedHomePositionAltitude").value<QObject*>();
    QVERIFY(altitudeFact);
    QCOMPARE(altitudeFact->property("rawValue").toDouble(), 488.0);
    QQuickItem* const homeStatus = findVisibleItem(_rootItem, QLatin1String(kHomeStatus), 0);
    QVERIFY(homeStatus);
    const QString altitude = altitudeFact->property("valueString").toString();
    QVERIFY(!altitude.isEmpty());
    QVERIFY(homeStatus->property("text").toString().contains(altitude));
    vehicle->_setUnderway(false);

    // Choosing no template starts manual mission editing
    QVERIFY2(clickButton(QStringLiteral("planCreator_No Template")), "Failed to click No Template");
    QVERIFY2(waitForCondition([&] { return planView().currentTab() == QStringLiteral("mission"); }, TestTimeout::mediumMs(), QStringLiteral("mission")),
             "No Template did not open the Mission tab");
    QCOMPARE(_editingLayer(), kPanelLayerMission);
}

void PlanPanelUITest::_testLockedTabsKeepClicksFromTheMap()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    QSignalSpy homeSetSpy(controller, &MissionController::homePositionSetChanged);

    // The tabs hang over the map, where a click on the Plan tab's layer would set home
    for (const QString& tab : {QStringLiteral("mission"), QStringLiteral("fence"), QStringLiteral("rally")}) {
        verifyEnabled(tabObjectName(tab), false, QStringLiteral("%1 tab locked before home").arg(tab));
        QVERIFY2(clickItemFraction(tabObjectName(tab), 0.3, 0.5), qPrintable(QStringLiteral("Failed to click the locked %1 tab").arg(tab)));
        QVERIFY2(homeSetSpy.isEmpty() && !controller->homePositionSet(), qPrintable(QStringLiteral("Click on the locked %1 tab set home on the map behind it").arg(tab)));
        QCOMPARE(planView().currentTab(), QStringLiteral("plan"));
    }
}

void PlanPanelUITest::_testTabSelectionDrivesEditingLayer()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    struct TabState
    {
        const char* tab;
        int layer;
        bool toolStripVisible;
        bool fenceInteractive;
        bool rallyInteractive;
        const char* statusHint;  // Empty: no hint pill
    };

    // One UI session walks all tabs since each step starts from the state the previous one left
    const TabState states[] = {
        {"mission", kPanelLayerMission, true, false, false, ""},
        {"fence", kPanelLayerFence, false, true, false, ""},
        {"rally", kPanelLayerRally, false, false, true, "Click in map to add rally points"},
        {"plan", kPanelLayerPlan, false, false, false, "Click in map to move Home"},
    };

    // Only the Plan tab, where home is set, can be opened until there is a home position
    verifyText(QLatin1String(kStatusHint), QStringLiteral("Click in map to set Home"), QStringLiteral("plan tab without home"));
    for (const QString& tab : {QStringLiteral("mission"), QStringLiteral("fence"), QStringLiteral("rally")}) {
        verifyEnabled(tabObjectName(tab), false, QStringLiteral("%1 tab without home").arg(tab));
    }
    QVERIFY_NO_FAILURE();
    QVERIFY_NO_FAILURE(planView().setHome());

    for (const TabState& state : states) {
        const QString tab = QLatin1String(state.tab);
        QVERIFY2(planView().selectTab(tab), qPrintable(QStringLiteral("Failed to select the %1 tab").arg(tab)));

        QVERIFY2(waitForCondition([&] { return _editingLayer() == state.layer; }, TestTimeout::mediumMs(), QStringLiteral("editing layer")),
                 qPrintable(QStringLiteral("%1 tab: expected editing layer %2 but found %3").arg(tab).arg(state.layer).arg(_editingLayer())));
        verifyProperty(tabObjectName(tab), "current", true, tab);
        verifyVisibility(pageObjectName(tab), true, tab);
        verifyVisibility(QString::fromLatin1(kTakeoffButton), state.toolStripVisible, tab);
        verifyProperty(QStringLiteral("planView_map"), "fenceInteractive", state.fenceInteractive, tab);
        verifyProperty(QStringLiteral("planView_map"), "rallyInteractive", state.rallyInteractive, tab);
        const QString statusHint = QLatin1String(state.statusHint);
        verifyVisibility(QLatin1String(kStatusHint), !statusHint.isEmpty(), tab);
        if (!statusHint.isEmpty()) {
            verifyText(QLatin1String(kStatusHint), statusHint, tab);
        }
        for (const QString& other : {QStringLiteral("plan"), QStringLiteral("mission"), QStringLiteral("fence"), QStringLiteral("rally")}) {
            if (other != tab) {
                verifyVisibility(pageObjectName(other), false, QStringLiteral("%1 page hidden on %2 tab").arg(other, tab));
                verifyProperty(tabObjectName(other), "current", false, tab);
            }
        }
        QVERIFY_NO_FAILURE();
    }
}

void PlanPanelUITest::_testDisabledTabsDoNotPassClicksToTheMap()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    QVERIFY(!controller->homePositionSet());

    // A map click on the Plan tab sets home, so one passed through a disabled tab would set it behind the tab
    for (const QString& tab : {QStringLiteral("mission"), QStringLiteral("fence"), QStringLiteral("rally")}) {
        QVERIFY_NO_FAILURE(verifyEnabled(tabObjectName(tab), false, QStringLiteral("%1 tab without home").arg(tab)));
        QVERIFY2(clickButton(tabObjectName(tab)), qPrintable(QStringLiteral("Failed to click the %1 tab").arg(tab)));
        QVERIFY2(!controller->homePositionSet(), qPrintable(QStringLiteral("Clicking the disabled %1 tab set home").arg(tab)));
        QCOMPARE(planView().currentTab(), QStringLiteral("plan"));
    }

    // The gap between two pills
    QQuickItem* const missionTab = findVisibleItem(_rootItem, tabObjectName(QStringLiteral("mission")));
    QQuickItem* const fenceTab = findVisibleItem(_rootItem, tabObjectName(QStringLiteral("fence")));
    QVERIFY(missionTab && fenceTab);
    const QPointF gap((missionTab->mapToScene(QPointF(missionTab->width() / 2, missionTab->height())) + fenceTab->mapToScene(QPointF(fenceTab->width() / 2, 0))) / 2);
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, gap.toPoint());
    QVERIFY2(!controller->homePositionSet(), "Clicking between two tabs set home");

    // The other buttons stay on the tab bar too: a right drag on the map would orbit the camera
    const auto [map, camera] = planView().geoMap();
    QVERIFY_NO_FAILURE();
    const double headingBefore = camera->heading();
    const QPoint start = fenceTab->mapToScene(QPointF(fenceTab->width() / 2, fenceTab->height() / 2)).toPoint();
    QTest::mousePress(_window, Qt::RightButton, Qt::NoModifier, start);
    constexpr int steps = 10;
    for (int i = 1; i <= steps; i++) {
        QTest::mouseMove(_window, start + (QPoint(-80, 0) * i / steps));
    }
    QTest::mouseRelease(_window, Qt::RightButton, Qt::NoModifier, start + QPoint(-80, 0));
    QVERIFY2(
        qFuzzyCompare(camera->heading() + 1, headingBefore + 1), qPrintable(QStringLiteral("A right drag on the tab bar turned the map to heading %1").arg(camera->heading())));
}

void PlanPanelUITest::_testDefaultAltitudeChipOpensPlanTab()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_setHomeAndOpenMission());
    QVERIFY2(clickButton(QStringLiteral("planPanel_defaultAltitudeChip")), "Failed to click the default altitude chip");
    QVERIFY2(waitForCondition([&] { return planView().currentTab() == QStringLiteral("plan"); }, TestTimeout::mediumMs(), QStringLiteral("chip to plan")),
             "Default altitude chip did not open the Plan tab");
}

void PlanPanelUITest::_testMissionListFollowsItemsAndSelection()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(2));

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    QCOMPARE(planView().currentTab(), QStringLiteral("mission"));

    // Settings item, takeoff and two waypoints each get a row
    for (int seq = 0; seq < 4; seq++) {
        QVERIFY2(findVisibleItem(_rootItem, rowObjectName(seq)), qPrintable(QStringLiteral("Row %1 missing from the mission list").arg(seq)));
    }
    QVERIFY_NO_FAILURE();

    // The newest item is current; its inspector title follows it
    QVERIFY2(waitForCondition([&] { return controller->currentPlanViewSeqNum() == 3; }, TestTimeout::mediumMs(), QStringLiteral("newest item current")),
             qPrintable(QStringLiteral("Newest item is not current (current is %1)").arg(controller->currentPlanViewSeqNum())));
    verifyProperty(rowObjectName(3), "_current", true, QStringLiteral("newest row current"));
    QVERIFY_NO_FAILURE(verifyText(QString::fromLatin1(kInspectorTitle), controller->currentPlanViewItem()->commandName(), QStringLiteral("inspector title")));

    QVERIFY2(clickButton(rowObjectName(1)), "Failed to click row 1");
    QVERIFY2(waitForCondition([&] { return controller->currentPlanViewSeqNum() == 1; }, TestTimeout::mediumMs(), QStringLiteral("row selects item")),
             "Clicking a row did not select its item");
    verifyProperty(rowObjectName(1), "_current", true, QStringLiteral("clicked row current"));
    verifyProperty(rowObjectName(3), "_current", false, QStringLiteral("old row no longer current"));
    QVERIFY_NO_FAILURE(verifyText(QString::fromLatin1(kInspectorTitle), controller->currentPlanViewItem()->commandName(), QStringLiteral("inspector title after click")));

    // The mission settings item cannot be deleted
    QVERIFY2(clickButton(rowObjectName(0)), "Failed to click row 0");
    QVERIFY2(waitForCondition([&] { return controller->currentPlanViewSeqNum() == 0; }, TestTimeout::mediumMs(), QStringLiteral("settings row selected")),
             "Clicking the settings row did not select it");
    verifyVisibility(QLatin1String(kInspectorDelete), false, QStringLiteral("delete hidden for the settings item"));
    QVERIFY_NO_FAILURE(verifyVisibility(QLatin1String(kInspectorMenu), false, QStringLiteral("menu hidden for the settings item")));

    QVERIFY2(clickButton(rowObjectName(3)), "Failed to click row 3");
    QVERIFY2(
        waitForCondition([&] { return controller->currentPlanViewSeqNum() == 3; }, TestTimeout::mediumMs(), QStringLiteral("row 3 selected")), "Clicking row 3 did not select it");

    // An invalid field in the editor blocks deleting the item until it is corrected
    QQuickItem* editorField = nullptr;
    QVERIFY2(waitForCondition(
                 [&] {
                     editorField = findFactTextField(findVisibleItem(_rootItem, QStringLiteral("planPanel_inspectorEditor"), 0));
                     return editorField != nullptr;
                 },
                 TestTimeout::mediumMs(), QStringLiteral("editor field")),
             "The item editor shows no Fact text field");
    const QVariant validValue = editorField->property("fact").value<QObject*>()->property("valueString");
    QVERIFY2(enterInvalidValue(editorField), "Non-numeric value was accepted");
    QVERIFY2(clickButton(QLatin1String(kInspectorDelete)), "Failed to click the inspector delete button");
    QCOMPARE(controller->visualItems()->count(), 4);
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    QVERIFY(QMetaObject::invokeMethod(map, "itemSelected", Q_ARG(int, 1)));
    QCOMPARE(controller->currentPlanViewSeqNum(), 3);
    QVERIFY(restoreValidValue(editorField, validValue));

    QVERIFY2(clickButton(QLatin1String(kInspectorDelete)), "Failed to click the inspector delete button");
    QVERIFY2(waitForCondition([&] { return controller->visualItems()->count() == 3; }, TestTimeout::mediumMs(), QStringLiteral("item deleted")),
             "Inspector delete did not remove the item");
    QVERIFY2(
        waitForCondition([&] { return !findVisibleItem(_rootItem, rowObjectName(3), 0); }, TestTimeout::mediumMs(), QStringLiteral("row removed")), "Deleted item still has a row");
}

void PlanPanelUITest::_testItemsAddedOnPlanTabSwitchToMission()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(planView().clickMap(0.4, 0.5));
    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    QVERIFY2(waitForCondition([&] { return controller->homePositionSet(); }, TestTimeout::mediumMs(), QStringLiteral("home set")), "Home was not set");
    QCOMPARE(planView().currentTab(), QStringLiteral("plan"));

    controller->insertSimpleMissionItem(QGeoCoordinate(47.3979, 8.5459), controller->visualItems()->count(), true /* makeCurrentItem */);
    QVERIFY2(waitForCondition([&] { return planView().currentTab() == QStringLiteral("mission"); }, TestTimeout::mediumMs(), QStringLiteral("switch to mission")),
             "Adding an item while on the Plan tab did not open the Mission tab");

    // Items added while already on another tab leave the tab alone
    QVERIFY2(planView().selectTab(QStringLiteral("fence")), "Failed to open the Fence tab");
    controller->insertSimpleMissionItem(QGeoCoordinate(47.3981, 8.5461), controller->visualItems()->count(), true /* makeCurrentItem */);
    QVERIFY2(waitForCondition([&] { return controller->visualItems()->count() == 3; }, TestTimeout::mediumMs(), QStringLiteral("second item")), "Second item was not inserted");
    QCOMPARE(planView().currentTab(), QStringLiteral("fence"));

    // Clearing the plan returns to the Plan tab, even when rally points are cleared after the mission
    PlanMasterController* const masterController = planView().planMasterController();
    QVERIFY(masterController);
    masterController->rallyPointController()->addPoint(QGeoCoordinate(47.3983, 8.5463));
    QVERIFY(masterController->rallyPointController()->containsItems());
    masterController->removeAll();
    QVERIFY2(waitForCondition([&] { return planView().currentTab() == QStringLiteral("plan"); }, TestTimeout::mediumMs(), QStringLiteral("cleared plan")),
             "Clearing the plan did not return to the Plan tab");
}

void PlanPanelUITest::_testIncompleteItemsAreFlagged()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_setHomeAndOpenMission());

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    const QVariantList complexItems = controller->property("complexMissionItems").toList();
    QVERIFY2(!complexItems.isEmpty(), "No complex mission items available");
    const QString canonicalName = complexItems.first().toMap().value(QStringLiteral("canonicalName")).toString();

    // A pattern without its area defined cannot be saved yet
    VisualMissionItem* const complexItem = controller->insertComplexMissionItem(canonicalName, QGeoCoordinate(47.3977, 8.5455), 1, true);
    QVERIFY(complexItem);
    QVERIFY2(complexItem->readyForSaveState() != VisualMissionItem::ReadyForSave, "Pattern item without an area should be incomplete");

    const int sequenceNumber = complexItem->sequenceNumber();
    QVERIFY2(findVisibleItem(_rootItem, rowObjectName(sequenceNumber)), "Row for the pattern item missing");
    verifyProperty(QStringLiteral("planPanel_missionRowIndex_") + QString::number(sequenceNumber), "text", QStringLiteral("?"), QStringLiteral("incomplete row marker"));
    QVERIFY2(waitForCondition(
                 [&] {
                     QQuickItem* const summary = findVisibleItem(_rootItem, QStringLiteral("planPanel_missionSummary"), 0);
                     return summary && summary->property("text").toString().contains(QStringLiteral("1"));
                 },
                 TestTimeout::mediumMs(), QStringLiteral("summary counts incomplete")),
             "Mission summary does not report the incomplete item");
    QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("planPanel_tabBadge_mission"), true, QStringLiteral("mission tab warning badge")));

    auto* const survey = qobject_cast<TransectStyleComplexItem*>(complexItem);
    QVERIFY(survey);
    survey->setWizardMode(false);
    survey->cameraCalc()->setDistanceMode(QGroundControlQmlGlobal::AltitudeFrameCalcAboveTerrain);
    setSquareArea(survey->surveyAreaPolygon(), QGeoCoordinate(47.3977, 8.5455), 200);
    QCOMPARE(survey->readyForSaveState(), VisualMissionItem::NotReadyForSaveTerrain);
    QQuickItem* const row = findVisibleItem(_rootItem, rowObjectName(sequenceNumber), 0);
    QVERIFY(row);
    QVERIFY(!row->property("_ready").toBool());
    survey->cameraCalc()->setDistanceMode(QGroundControlQmlGlobal::AltitudeFrameRelative);
    QCOMPARE(survey->readyForSaveState(), VisualMissionItem::ReadyForSave);
    QVERIFY(row->property("_ready").toBool());
    verifyVisibility(QStringLiteral("planPanel_tabBadge_mission"), false, QStringLiteral("terrain warning cleared"));
}

void PlanPanelUITest::_testDrillInShowsListOrInspector()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(2));
    MissionController* const controller = planView().missionController();
    QVERIFY(controller);

    // Split layout: list and inspector together, no back or step buttons
    QCOMPARE(_layoutMode(), QStringLiteral("split"));
    verifyVisibility(QLatin1String(kMissionList), true, QStringLiteral("split list"));
    verifyVisibility(QLatin1String(kInspectorLoader), true, QStringLiteral("split inspector"));
    QVERIFY_NO_FAILURE(verifyVisibility(QLatin1String(kInspectorBack), false, QStringLiteral("split back button")));

    QQuickItem* const listInspector = findVisibleItem(_rootItem, QLatin1String(kListInspector));
    QVERIFY(listInspector);
    listInspector->setProperty("layoutModeOverride", QStringLiteral("drillIn"));
    QVERIFY2(
        waitForCondition([&] { return _layoutMode() == QStringLiteral("drillIn"); }, TestTimeout::mediumMs(), QStringLiteral("drill-in layout")), "Layout override did not apply");

    // Drill-in starts on the list even though an item is current
    verifyVisibility(QLatin1String(kMissionList), true, QStringLiteral("drill-in list"));
    QVERIFY_NO_FAILURE(verifyVisibility(QLatin1String(kInspectorLoader), false, QStringLiteral("drill-in inspector hidden")));

    QVERIFY2(clickButton(rowObjectName(2)), "Failed to click row 2");
    verifyVisibility(QLatin1String(kInspectorLoader), true, QStringLiteral("inspector after row click"));
    verifyVisibility(QLatin1String(kMissionList), false, QStringLiteral("list hidden while inspecting"));
    verifyVisibility(QLatin1String(kInspectorBack), true, QStringLiteral("back button"));
    QCOMPARE(controller->currentPlanViewSeqNum(), 2);
    QVERIFY_NO_FAILURE();

    // Stepping moves the selection without returning to the list
    QVERIFY2(clickButton(QLatin1String(kInspectorNext)), "Failed to click Next");
    QVERIFY2(
        waitForCondition([&] { return controller->currentPlanViewSeqNum() == 3; }, TestTimeout::mediumMs(), QStringLiteral("next item")), "Next did not select the following item");
    verifyEnabled(QLatin1String(kInspectorNext), false, QStringLiteral("next disabled on the last item"));
    verifyEnabled(QLatin1String(kInspectorPrevious), true, QStringLiteral("previous enabled"));
    QVERIFY_NO_FAILURE(verifyVisibility(QLatin1String(kMissionList), false, QStringLiteral("list stays hidden while stepping")));

    QVERIFY2(clickButton(QLatin1String(kInspectorPrevious)), "Failed to click Previous");
    QVERIFY2(waitForCondition([&] { return controller->currentPlanViewSeqNum() == 2; }, TestTimeout::mediumMs(), QStringLiteral("previous item")),
             "Previous did not select the preceding item");

    QVERIFY2(clickButton(QLatin1String(kInspectorBack)), "Failed to click Back");
    verifyVisibility(QLatin1String(kMissionList), true, QStringLiteral("list after back"));
    verifyVisibility(QLatin1String(kInspectorLoader), false, QStringLiteral("inspector after back"));
    QCOMPARE(controller->currentPlanViewSeqNum(), 2);
}

void PlanPanelUITest::_testMapItemSelectionOpensClosedPanel()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(2));
    MissionController* const controller = planView().missionController();
    QVERIFY(controller);

    QQuickItem* const rightPanel = findVisibleItem(_rootItem, QStringLiteral("planView_rightPanel"));
    QVERIFY(rightPanel);
    const auto panelOnScreen = [&] { return rightPanel->x() + rightPanel->width() <= rightPanel->parentItem()->width() + 1; };
    QVERIFY(panelOnScreen());

    // The mission stats panel shares the bottom edge of the map with the toggle and must leave it clickable
    QCOMPARE(planView().currentTab(), QStringLiteral("mission"));
    QVERIFY2(clickButton(QStringLiteral("planView_rightPanelToggle")), "Failed to click the panel toggle");
    QVERIFY2(waitForCondition([&] { return !panelOnScreen(); }, TestTimeout::mediumMs(), QStringLiteral("panel closed")), "The toggle did not close the panel");

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    QVERIFY(QMetaObject::invokeMethod(map, "itemSelected", Q_ARG(int, 2)));
    QCOMPARE(controller->currentPlanViewSeqNum(), 2);
    QVERIFY2(waitForCondition(panelOnScreen, TestTimeout::mediumMs(), QStringLiteral("panel reopened")), "Selecting a mission item on the map did not reopen the closed panel");
    verifyVisibility(QLatin1String(kInspectorLoader), true, QStringLiteral("inspector of the selected item"));
}

void PlanPanelUITest::_testPanelHeightSelectsLayout()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(1));
    QVERIFY(_window);

    const QSize originalSize = _window->size();
    QCOMPARE(_layoutMode(), QStringLiteral("split"));
    QCOMPARE(_tabStyle(), QStringLiteral("text"));

    _window->resize(originalSize.width(), qRound(originalSize.height() * 0.2));
    QVERIFY2(waitForCondition([&] { return _layoutMode() == QStringLiteral("drillIn"); }, TestTimeout::mediumMs(), QStringLiteral("short window drill-in")),
             qPrintable(QStringLiteral("A %1x%2 window kept the split layout").arg(_window->width()).arg(_window->height())));
    QVERIFY2(waitForCondition([&] { return _tabStyle() == QStringLiteral("icon"); }, TestTimeout::mediumMs(), QStringLiteral("short window icon tabs")),
             "A short window kept the text tabs");

    _window->resize(originalSize);
    QVERIFY2(waitForCondition([&] { return _layoutMode() == QStringLiteral("split"); }, TestTimeout::mediumMs(), QStringLiteral("restored window split")),
             "Restoring the window height did not restore the split layout");
    QVERIFY2(waitForCondition([&] { return _tabStyle() == QStringLiteral("text"); }, TestTimeout::mediumMs(), QStringLiteral("restored window text tabs")),
             "Restoring the window height did not restore the text tabs");
}

void PlanPanelUITest::_testDividerResizesListAndInspector()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(2));

    QQuickItem* const listInspector = findItem(_rootItem, QLatin1String(kListInspector));
    QVERIFY(listInspector);
    QCOMPARE(_layoutMode(), QStringLiteral("split"));

    const auto dividerCenter = [&]() {
        QQuickItem* const divider = findVisibleItem(_rootItem, QStringLiteral("planPanel_listInspectorDivider"));
        return divider ? divider->mapToScene(QPointF(divider->width() / 2, divider->height() / 2)).toPoint() : QPoint(-1, -1);
    };
    const auto drag = [&](int deltaY) {
        const QPoint start = dividerCenter();
        QTest::mousePress(_window, Qt::LeftButton, Qt::NoModifier, start);
        QTest::mouseMove(_window, start + QPoint(0, deltaY / 2));
        QTest::mouseMove(_window, start + QPoint(0, deltaY));
        QTest::mouseRelease(_window, Qt::LeftButton, Qt::NoModifier, start + QPoint(0, deltaY));
    };
    const auto listHeight = [&]() { return listInspector->property("_splitListHeight").toReal(); };

    QVERIFY2(dividerCenter().x() >= 0, "Divider not visible with a selected item in the split layout");
    const qreal initialHeight = listHeight();
    QVERIFY2(listInspector->property("userListHeight").toReal() < 0, "List height should start automatic");

    drag(30);
    QVERIFY2(waitForCondition([&] { return qAbs(listHeight() - (initialHeight + 30)) < 2; }, TestTimeout::mediumMs(), QStringLiteral("drag down")),
             qPrintable(QStringLiteral("Dragging down 30 moved the list from %1 to %2").arg(initialHeight).arg(listHeight())));
    QVERIFY2(listInspector->property("userListHeight").toReal() >= 0, "Dragging did not set a user list height");

    drag(-15);
    QVERIFY2(waitForCondition([&] { return qAbs(listHeight() - (initialHeight + 15)) < 2; }, TestTimeout::mediumMs(), QStringLiteral("drag up")),
             qPrintable(QStringLiteral("Dragging up 15 left the list at %1").arg(listHeight())));

    // Neither side can be dragged below its minimum height
    const qreal minList = listInspector->property("_minListHeight").toReal();
    const qreal maxList = listInspector->height() - listInspector->property("_dividerHeight").toReal() - listInspector->property("_minInspectorHeight").toReal();
    drag(5 - dividerCenter().y());
    QVERIFY2(waitForCondition([&] { return qAbs(listHeight() - minList) < 2; }, TestTimeout::mediumMs(), QStringLiteral("minimum list height")),
             qPrintable(QStringLiteral("Dragging to the top left the list at %1, minimum is %2").arg(listHeight()).arg(minList)));
    // The selected item is the last row, which the shorter list has to scroll to
    QQuickItem* const list = findVisibleItem(_rootItem, QLatin1String(kMissionList), 0);
    QVERIFY(list);
    const auto selectedRowInView = [&]() { return currentRowInView(list); };
    const auto contentY = [&]() { return list->property("contentY").toReal(); };
    QVERIFY2(waitForCondition(selectedRowInView, TestTimeout::mediumMs(), QStringLiteral("selected row in view")), "Shrinking the list left the selected row out of view");

    // Selecting a row that is out of view slides to it from where the list is scrolled to, not from the previous selection
    MissionController* const controller = planView().missionController();
    list->setProperty("contentY", 0);
    controller->setCurrentPlanViewSeqNum(2, false);
    QVERIFY2(!selectedRowInView(), "The list jumped to the selected row");
    const QQuickItem* const row = list->property("currentItem").value<QQuickItem*>();
    QVERIFY(row);
    const qreal endY = row->y() + row->height() - list->height();
    QVERIFY2(waitForCondition([&] { return contentY() > 1 && contentY() < endY - 1; }, TestTimeout::mediumMs(), QStringLiteral("sliding to the selected row")),
             qPrintable(QStringLiteral("The list went to %1 without sliding, the selected row needs %2").arg(contentY()).arg(endY)));
    QVERIFY2(waitForCondition(selectedRowInView, TestTimeout::mediumMs(), QStringLiteral("row in view after sliding")), "The slide left the selected row out of view");

    // Shrinking the list leaves it alone when the selected row was already scrolled out of view
    controller->setCurrentPlanViewSeqNum(0, false);
    QVERIFY2(waitForCondition([&] { return contentY() < 1; }, TestTimeout::mediumMs(), QStringLiteral("first row in view")), "Selecting the first row left it out of view");
    drag(qRound(minList / 2));
    QVERIFY2(waitForCondition([&] { return listHeight() > minList * 1.4; }, TestTimeout::mediumMs(), QStringLiteral("taller list")), "Dragging down did not make the list taller");
    const qreal scrolledY = list->property("contentHeight").toReal() - list->height();
    list->setProperty("contentY", scrolledY);
    QVERIFY2(!selectedRowInView(), "Scrolling to the end left the first row in view");
    drag(5 - dividerCenter().y());
    QVERIFY2(waitForCondition([&] { return qAbs(listHeight() - minList) < 2; }, TestTimeout::mediumMs(), QStringLiteral("minimum list height again")),
             "Dragging to the top did not shrink the list");
    QVERIFY2(qAbs(contentY() - scrolledY) < 1, "Shrinking the list moved it away from where it was scrolled to");

    drag(_window->height() - 5 - dividerCenter().y());
    QVERIFY2(waitForCondition([&] { return qAbs(listHeight() - maxList) < 2; }, TestTimeout::mediumMs(), QStringLiteral("minimum inspector height")),
             qPrintable(QStringLiteral("Dragging to the bottom left the list at %1, maximum is %2").arg(listHeight()).arg(maxList)));

    // Double click returns to the height of the list content
    const QPoint center = dividerCenter();
    QTest::mouseDClick(_window, Qt::LeftButton, Qt::NoModifier, center);
    QVERIFY2(waitForCondition([&] { return qAbs(listHeight() - initialHeight) < 2; }, TestTimeout::mediumMs(), QStringLiteral("reset")),
             qPrintable(QStringLiteral("Double click left the list at %1, expected %2").arg(listHeight()).arg(initialHeight)));
}

void PlanPanelUITest::_testFenceAndRallyListsScrollToSelection()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());
    QVERIFY_NO_FAILURE(_buildMission(2));

    GeoFenceController* const fence = planView().planMasterController()->geoFenceController();
    RallyPointController* const rally = planView().planMasterController()->rallyPointController();
    const QGeoCoordinate center(47.3977, 8.5456);
    for (int i = 0; i < 40; i++) {
        fence->addInclusionCircle(center.atDistanceAndAzimuth(200, 315), center.atDistanceAndAzimuth(200, 135));
        rally->addPoint(center.atDistanceAndAzimuth(i * 5, 90));
    }

    const auto selectOnMap = [&](const QString& tab, int index) {
        if (tab == QStringLiteral("fence")) {
            fence->clearAllInteractive();
            fence->circles()->value<QGCFenceCircle*>(index)->setInteractive(true);
        } else {
            rally->setCurrentRallyPoint(rally->points()->get(index));
        }
    };

    for (const QString& tab : {QStringLiteral("fence"), QStringLiteral("rally")}) {
        QVERIFY2(planView().selectTab(tab), qPrintable(QStringLiteral("Failed to open the %1 tab").arg(tab)));
        const QQuickItem* const list = findVisibleItem(_rootItem, QStringLiteral("planPanel_%1List").arg(tab));
        QVERIFY(list);
        for (const int index : {0, 39, 20}) {
            selectOnMap(tab, index);
            const auto selectedRowInView = [&]() {
                const QQuickItem* const row = list->property("currentItem").value<QQuickItem*>();
                return row && row->property("selected").toBool() && list->property("currentIndex").toInt() == index && currentRowInView(list);
            };
            QVERIFY2(waitForCondition(selectedRowInView, TestTimeout::mediumMs(), QStringLiteral("selected row in view")),
                     qPrintable(QStringLiteral("The %1 list left selected row %2 out of view").arg(tab).arg(index)));
        }
    }
}

void PlanPanelUITest::_testItemMenuActsOnInspectedItem()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(2));

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    VisualMissionItem* const item = controller->currentPlanViewItem();
    QVERIFY(item);
    const int itemIndex = controller->visualItems()->indexOf(item);
    QVERIFY(itemIndex > 0);
    const QmlObjectListModel* const visualItems = controller->visualItems();
    const QGeoCoordinate previousCoordinate = visualItems->value<VisualMissionItem*>(itemIndex - 1)->coordinate();
    QVERIFY2(item->coordinate().distanceTo(previousCoordinate) > 1.0, "The inspected item must start away from the previous item");

    QVERIFY2(clickButton(QLatin1String(kInspectorMenu)), "Failed to click the inspector menu button");
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("missionItemMenu_editPosition")), "Item menu did not open");
    verifyEnabled(QStringLiteral("missionItemMenu_editPosition"), true, QStringLiteral("edit position"));
    // Offline there is no vehicle position to move to
    verifyEnabled(QStringLiteral("missionItemMenu_moveToVehicle"), false, QStringLiteral("move to vehicle"));
    QVERIFY_NO_FAILURE(verifyEnabled(QStringLiteral("missionItemMenu_moveToPrevious"), true, QStringLiteral("move to previous")));

    QVERIFY2(clickButton(QStringLiteral("missionItemMenu_moveToPrevious")), "Failed to click Move to previous");
    QVERIFY2(waitForCondition([&] { return item->coordinate().distanceTo(previousCoordinate) < 1.0; }, TestTimeout::mediumMs(), QStringLiteral("item moved")),
             "Move to previous did not move the inspected item");
}

void PlanPanelUITest::_testVehicleClassComboChangesToolStrip_data()
{
    QTest::addColumn<int>("startClass");
    QTest::addColumn<int>("chosenClass");
    QTest::addColumn<bool>("takeoffVisible");

    QTest::newRow("multi-rotor to rover") << int(QGCMAVLink::VehicleClassMultiRotor) << int(QGCMAVLink::VehicleClassRoverBoat) << false;
    QTest::newRow("rover to multi-rotor") << int(QGCMAVLink::VehicleClassRoverBoat) << int(QGCMAVLink::VehicleClassMultiRotor) << true;
}

void PlanPanelUITest::_testVehicleClassComboChangesToolStrip()
{
    QFETCH(int, startClass);
    QFETCH(int, chosenClass);
    QFETCH(bool, takeoffVisible);

    AppSettings* const appSettings = SettingsManager::instance()->appSettings();
    Fact* const vehicleClass = appSettings->offlineEditingVehicleClass();
    Fact* const firmwareClass = appSettings->offlineEditingFirmwareClass();
    firmwareClass->setRawValue(QGCMAVLink::FirmwareClassPX4);
    vehicleClass->setRawValue(startClass);

    QVERIFY_NO_FAILURE(_startPlanPanel());

    QQuickItem* const combo = findVisibleItem(_rootItem, QStringLiteral("planPanel_vehicleTypeCombo"));
    QVERIFY2(combo, "Vehicle type combo not shown for an empty offline plan");
    int chosenIndex = -1;
    const QVariantList enumValues = vehicleClass->enumValues();
    for (int i = 0; i < enumValues.size(); i++) {
        if (enumValues.at(i).toInt() == chosenClass) {
            chosenIndex = i;
        }
    }
    QVERIFY2(chosenIndex >= 0, "Chosen vehicle class is not offered by the combo");
    QVERIFY(QMetaObject::invokeMethod(combo, "activated", Q_ARG(int, chosenIndex)));
    QVERIFY2(waitForCondition([&] { return vehicleClass->rawValue().toInt() == chosenClass; }, TestTimeout::mediumMs(), QStringLiteral("vehicle class")),
             "Choosing a vehicle type did not change the offline vehicle class");

    QVERIFY_NO_FAILURE(_setHomeAndOpenMission());
    verifyVisibility(QLatin1String(kWaypointButton), true, QStringLiteral("tool strip after changing vehicle"));
    verifyVisibility(QLatin1String(kTakeoffButton), takeoffVisible, QStringLiteral("takeoff after changing vehicle"));
}

void PlanPanelUITest::_testVehicleChoiceMatchesWholePlan()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    PlanMasterController* const plan = planView().planMasterController();
    QVERIFY(plan);
    const QGeoCoordinate center(47.3977, 8.5456);
    Fact* const vehicleClass = SettingsManager::instance()->appSettings()->offlineEditingVehicleClass();
    const auto verifySelection = [this](bool editable) {
        verifyVisibility(QStringLiteral("planPanel_firmwareCombo"), editable, QStringLiteral("firmware choice"));
        verifyVisibility(QStringLiteral("planPanel_vehicleTypeCombo"), editable, QStringLiteral("vehicle choice"));
        verifyVisibility(QStringLiteral("planPanel_firmwareLabel"), !editable, QStringLiteral("firmware label"));
        verifyVisibility(QStringLiteral("planPanel_vehicleTypeLabel"), !editable, QStringLiteral("vehicle label"));
    };
    verifySelection(true);
    for (const QString& element : {QStringLiteral("fence"), QStringLiteral("return"), QStringLiteral("rally")}) {
        if (element == QStringLiteral("fence")) {
            plan->geoFenceController()->addInclusionCircle(center.atDistanceAndAzimuth(200, 315), center.atDistanceAndAzimuth(200, 135));
        } else if (element == QStringLiteral("return")) {
            plan->geoFenceController()->setBreachReturnPoint(center);
        } else {
            plan->rallyPointController()->addPoint(center);
        }
        verifySelection(false);
        verifyEnabled(QStringLiteral("planToolbar_saveButton"), true, QStringLiteral("save whole plan"));
        vehicleClass->setRawValue(QGCMAVLink::vehicleClass(plan->controllerVehicle()->vehicleType()) == QGCMAVLink::VehicleClassFixedWing
                                      ? QGCMAVLink::VehicleClassMultiRotor
                                      : QGCMAVLink::VehicleClassFixedWing);
        QVERIFY_NO_FAILURE(verifyText(QStringLiteral("planPanel_vehicleTypeLabel"), plan->controllerVehicle()->vehicleTypeString(), QStringLiteral("locked plan type")));
        plan->removeAll();
        verifySelection(true);
        QVERIFY_NO_FAILURE(verifyEnabled(QStringLiteral("planToolbar_saveButton"), false, QStringLiteral("empty plan cannot be saved")));
    }
}

void PlanPanelUITest::_testComplexItemEditorFitsInspector()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(planView().clickMap(0.4, 0.5));
    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    QVERIFY2(waitForCondition([&] { return controller->homePositionSet(); }, TestTimeout::mediumMs(), QStringLiteral("home set")), "Home was not set");

    // The Survey template inserts settings, takeoff, the survey and land
    QVERIFY2(clickButton(QStringLiteral("planCreator_Survey")), "Failed to click the Survey template");
    QVERIFY2(waitForCondition([&] { return controller->visualItems()->count() == 4; }, TestTimeout::mediumMs(), QStringLiteral("survey template")),
             "Survey template did not create the plan");
    QVERIFY2(waitForCondition([&] { return planView().currentTab() == QStringLiteral("mission"); }, TestTimeout::mediumMs(), QStringLiteral("mission tab")),
             "Survey template did not open the Mission tab");
    VisualMissionItem* const survey = controller->visualItems()->value<VisualMissionItem*>(2);
    QVERIFY(survey);
    QVERIFY(survey->isSurveyItem());
    const int surveySeq = survey->sequenceNumber();
    QVERIFY2(clickButton(rowObjectName(surveySeq)), "Failed to click the survey row");
    QVERIFY2(waitForCondition([&] { return controller->currentPlanViewItem() == survey; }, TestTimeout::mediumMs(), QStringLiteral("survey selected")),
             "Clicking the survey row did not select it");

    verifyText(QString::fromLatin1(kInspectorTitle), survey->commandName(), QStringLiteral("survey inspector title"));
    QQuickItem* const editorLoader = findVisibleItem(_rootItem, QStringLiteral("planPanel_inspectorEditor"));
    QQuickItem* const flickable = findVisibleItem(_rootItem, QStringLiteral("planPanel_inspectorFlickable"));
    QVERIFY(editorLoader);
    QVERIFY(flickable);
    QVERIFY2(waitForCondition([&] { return editorLoader->property("item").value<QQuickItem*>() != nullptr; }, TestTimeout::mediumMs(), QStringLiteral("survey editor loaded")),
             "Survey editor did not load in the inspector");
    QQuickItem* const editor = editorLoader->property("item").value<QQuickItem*>();
    QVERIFY2(
        waitForCondition([&] { return editor->width() > 0 && editor->width() <= flickable->width(); }, TestTimeout::mediumMs(), QStringLiteral("survey editor fits inspector")),
        qPrintable(QStringLiteral("Survey editor is %1 wide in a %2 wide inspector").arg(editor->width()).arg(flickable->width())));
    QVERIFY2(flickable->property("contentHeight").toReal() > 0, "Survey editor has no content height");
}

void PlanPanelUITest::_testOpenedPlanShowsMissionTab()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(1));
    PlanMasterController* const masterController = planView().planMasterController();
    QVERIFY(masterController);
    const QString planFile = tempFilePath(QStringLiteral("PlanPanelUITest.plan"));
    QVERIFY(masterController->saveToFile(planFile));

    masterController->removeAll();
    QVERIFY2(waitForCondition([&] { return planView().currentTab() == QStringLiteral("plan"); }, TestTimeout::mediumMs(), QStringLiteral("cleared plan")),
             "Clearing the plan did not return to the Plan tab");
    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    QCOMPARE(controller->visualItems()->count(), 1);

    QGCFileDialogController::setTestNextFileForAccept(planFile);
    QVERIFY2(clickButton(QStringLiteral("planToolbar_openButton")), "Failed to click Open");
    QVERIFY2(waitForCondition([] { return !QGCFileDialogController::testHookArmed(); }, TestTimeout::mediumMs(), QStringLiteral("file dialog shim consumed")),
             "Open: file dialog shim was not consumed");
    QVERIFY2(waitForCondition([&] { return controller->visualItems()->count() == 3; }, TestTimeout::mediumMs(), QStringLiteral("plan loaded")), "Open did not load the saved plan");
    QVERIFY2(waitForCondition([&] { return planView().currentTab() == QStringLiteral("mission"); }, TestTimeout::mediumMs(), QStringLiteral("mission tab")),
             "Opening a plan with items did not show the Mission tab");
    const int lastSeq = controller->visualItems()->value<VisualMissionItem*>(controller->visualItems()->count() - 1)->sequenceNumber();
    QVERIFY2(findVisibleItem(_rootItem, rowObjectName(lastSeq)), "Loaded plan has no row for its last item");
}

void PlanPanelUITest::_testOpenedPlanFitsTheFreeMapArea()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());
    // A plan that is taller than it is wide: its height is what the fit makes room for
    QVERIFY_NO_FAILURE(_setHomeAndOpenMission());
    QVERIFY2(clickButton(QLatin1String(kTakeoffButton)), "Failed to click Takeoff button");
    QVERIFY2(clickButton(QLatin1String(kWaypointButton)), "Failed to arm the Waypoint tool");
    planView().clickMap(0.4, 0.2);
    QVERIFY_NO_FAILURE(planView().clickMap(0.42, 0.7));
    QVERIFY2(waitForCondition([&] { return planView().missionController() && planView().missionController()->visualItems()->count() == 4; }, TestTimeout::mediumMs(),
                              QStringLiteral("mission built")),
             "Mission items were not inserted");
    PlanMasterController* const masterController = planView().planMasterController();
    QVERIFY(masterController);
    const QString planFile = tempFilePath(QStringLiteral("PlanPanelUITest.plan"));
    QVERIFY(masterController->saveToFile(planFile));

    // Opened from the Plan tab, where the map has no mission status over its bottom edge: it comes with the Mission
    // tab the opened plan switches to
    masterController->removeAll();
    QVERIFY2(waitForCondition([&] { return planView().currentTab() == QStringLiteral("plan"); }, TestTimeout::mediumMs(), QStringLiteral("cleared plan")),
             "Clearing the plan did not return to the Plan tab");
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    const double planTabViewportHeight = map->property("centerViewport").toRectF().height();

    QGCFileDialogController::setTestNextFileForAccept(planFile);
    QVERIFY2(clickButton(QStringLiteral("planToolbar_openButton")), "Failed to click Open");
    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    QVERIFY2(waitForCondition([&] { return controller->visualItems()->count() == 4; }, TestTimeout::mediumMs(), QStringLiteral("plan loaded")), "Open did not load the saved plan");
    QVERIFY2(waitForCondition(
                 [&] { return map->property("centerViewport").toRectF().height() < planTabViewportHeight - 10; }, TestTimeout::mediumMs(), QStringLiteral("mission status shown")),
             "The mission status did not take its part of the map");

    // Every item is in the part of the map that the tools leave free
    QString outside;
    const auto itemsInFreeArea = [&] {
        const QRectF viewport = map->property("centerViewport").toRectF().adjusted(-2, -2, 2, 2);
        for (int i = 1; i < controller->visualItems()->count(); i++) {
            const VisualMissionItem* const item = controller->visualItems()->value<VisualMissionItem*>(i);
            const QPointF point = mapScreenPoint(map, item->coordinate());
            if (!viewport.contains(point)) {
                outside =
                    QStringLiteral("item %1 at %2,%3, free area %4,%5 %6x%7")
                        .arg(i)
                        .arg(point.x())
                        .arg(point.y())
                        .arg(viewport.x())
                        .arg(viewport.y())
                        .arg(viewport.width())
                        .arg(viewport.height());
                return false;
            }
        }
        return true;
    };
    QVERIFY2(waitForCondition(itemsInFreeArea, TestTimeout::mediumMs(), QStringLiteral("plan fit to the free map area")), qPrintable(outside));
}

void PlanPanelUITest::_testConnectedVehicleFixesVehicleChoiceAndEnablesVehicleActions()
{
    runWithMockLink(
        [] { return MockLink::startPX4MockLink(); },
        [this](QPointer<MockLink>, Vehicle* vehicle) {
            QVERIFY_NO_FAILURE(_openPlanView());

            // A connected vehicle decides firmware and vehicle type, so the offline combos become labels
            verifyVisibility(QStringLiteral("planPanel_firmwareCombo"), false, QStringLiteral("firmware combo while connected"));
            verifyVisibility(QStringLiteral("planPanel_vehicleTypeCombo"), false, QStringLiteral("vehicle type combo while connected"));
            verifyText(QStringLiteral("planPanel_firmwareLabel"), vehicle->firmwareTypeString(), QStringLiteral("firmware label"));
            QVERIFY_NO_FAILURE(verifyText(QStringLiteral("planPanel_vehicleTypeLabel"), vehicle->vehicleTypeString(), QStringLiteral("vehicle type label")));

            PlanMasterController* const plan = planView().planMasterController();
            QVERIFY(plan);
            QTRY_VERIFY_WITH_TIMEOUT(!plan->syncInProgress(), TestTimeout::longMs());
            plan->geoFenceController()->setBreachReturnPoint(QGeoCoordinate(47.3977, 8.5456, 50.0));
            QVERIFY_NO_FAILURE(verifyEnabled(QStringLiteral("planToolbar_uploadButton"), true, QStringLiteral("upload breach return point")));
            plan->geoFenceController()->setBreachReturnPoint(QGeoCoordinate());

            QVERIFY_NO_FAILURE(_buildMission(1));
            QVERIFY_NO_FAILURE(verifyEnabled(QStringLiteral("planToolbar_uploadButton"), true, QStringLiteral("upload with items and a vehicle")));

            MissionController* const controller = planView().missionController();
            QVERIFY(controller);
            VisualMissionItem* const item = controller->currentPlanViewItem();
            QVERIFY(item);
            QVERIFY2(waitForCondition([&] { return vehicle->coordinate().isValid(); }, TestTimeout::mediumMs(), QStringLiteral("vehicle position")),
                     "MockLink vehicle never reported a position");
            QVERIFY2(item->coordinate().distanceTo(vehicle->coordinate()) > 1.0, "Item must start away from the vehicle");

            QVERIFY2(clickButton(QLatin1String(kInspectorMenu)), "Failed to click the inspector menu button");
            QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("missionItemMenu_moveToVehicle")), "Item menu did not open");
            QVERIFY_NO_FAILURE(verifyEnabled(QStringLiteral("missionItemMenu_moveToVehicle"), true, QStringLiteral("move to vehicle")));
            QVERIFY2(clickButton(QStringLiteral("missionItemMenu_moveToVehicle")), "Failed to click Move to vehicle");
            QVERIFY2(waitForCondition([&] { return item->coordinate().distanceTo(vehicle->coordinate()) < 1.0; }, TestTimeout::mediumMs(), QStringLiteral("item moved")),
                     "Move to vehicle did not move the inspected item");
        });
}

void PlanPanelUITest::_testVehicleConnectionKeepsPlanUntilDownload()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());
    QVERIFY_NO_FAILURE(_buildMission(1));
    PlanMasterController* const plan = planView().planMasterController();
    MissionController* const mission = planView().missionController();
    QVERIFY(plan && mission);
    const int originalCount = mission->visualItems()->count();
    const QGeoCoordinate originalWaypoint = mission->visualItems()->value<VisualMissionItem*>(originalCount - 1)->coordinate();
    QVERIFY(plan->dirtyForSave());

    Vehicle* vehicle = nullptr;
    const auto disconnect = qScopeGuard([this] { disconnectMockLink(); });
    QVERIFY(connectMockLinkAndWaitReady([] { return MockLink::startPX4MockLinkWithMission(); }, vehicle));
    QTRY_VERIFY_WITH_TIMEOUT(vehicle->initialPlanRequestComplete(), TestTimeout::longMs());
    QTRY_VERIFY_WITH_TIMEOUT(!plan->syncInProgress(), TestTimeout::longMs());
    QVERIFY(!dialogVisible(QStringLiteral("Plan View")));
    QCOMPARE(mission->visualItems()->count(), originalCount);
    QCOMPARE(mission->visualItems()->value<VisualMissionItem*>(originalCount - 1)->coordinate(), originalWaypoint);
    QVERIFY(plan->dirtyForSave());

    const auto openDownload = [this] { return clickButton(QStringLiteral("planToolbar_hamburgerButton")) && clickButton(QStringLiteral("planToolbar_downloadButton")); };
    QVERIFY(openDownload());
    QVERIFY(waitForDialog(QStringLiteral("Download")));
    QVERIFY(rejectDialog());
    QCOMPARE(mission->visualItems()->count(), originalCount);
    QCOMPARE(mission->visualItems()->value<VisualMissionItem*>(originalCount - 1)->coordinate(), originalWaypoint);
    QVERIFY(plan->dirtyForSave());

    QVERIFY(openDownload());
    QVERIFY(waitForDialog(QStringLiteral("Download")));
    QVERIFY(acceptDialog());
    QTRY_VERIFY_WITH_TIMEOUT(!plan->syncInProgress() && !plan->dirtyForSave(), TestTimeout::longMs());
    QCOMPARE(mission->visualItems()->count(), 4);
    const auto* const downloadedWaypoint = mission->visualItems()->value<SimpleMissionItem*>(2);
    QVERIFY(downloadedWaypoint);
    QCOMPARE(downloadedWaypoint->command(), MAV_CMD_NAV_WAYPOINT);
    QVERIFY(downloadedWaypoint->coordinate().distanceTo(originalWaypoint) > 1.0);

    disconnectMockLink();
    QVERIFY(!dialogVisible(QStringLiteral("Plan View")));
    QVERIFY(mission->containsItems());
}
