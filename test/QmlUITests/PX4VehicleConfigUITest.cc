#include "PX4VehicleConfigUITest.h"

#include <QtCore/QPointer>
#include <QtCore/QScopeGuard>
#include <QtCore/QScopedValueRollback>
#include <QtQml/QQmlApplicationEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

#include "Fact.h"
#include "GeometryImage.h"
#include "MockLink.h"
#include "ParameterManager.h"
#include "QGCPalette.h"
#include "Vehicle.h"
#include "VehicleComponent.h"

UT_REGISTER_TEST(PX4VehicleConfigUITest)

void PX4VehicleConfigUITest::_testNavigateVehicleConfig()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* vehicle) {
                        QVERIFY_NO_FAILURE(navigateToConfigureView());

                        // -------------------------------------------------------------------------
                        // Click Overview
                        // -------------------------------------------------------------------------
                        QVERIFY2(clickButton(QStringLiteral("vehicleConfig_summary")), "Failed to click Overview button");
                        QTest::qWait(_viewDelay);

                        // The Overview page lists what the vehicle still needs and shows the values of the components that have values to show
                        for (const QString& itemName : {QStringLiteral("vehicleSummary_tile_Airframe"), QStringLiteral("vehicleSummary_tile_Sensors"),
                                                        QStringLiteral("vehicleSummary_card_Airframe"), QStringLiteral("vehicleSummary_card_Flight Modes")}) {
                            QQuickItem* const item = findItem(_rootItem, itemName);
                            QVERIFY2(item, qPrintable(itemName));
                            QVERIFY2(item->isVisible(), qPrintable(itemName));
                        }

                        // Each control on the Overview page opens its component's setup page
                        const auto openedComponentName = [this]() {
                            QQuickItem* const panelLoader = findItem(_rootItem, QStringLiteral("vehicleConfig_panelLoader"));
                            const auto* const component = panelLoader ? panelLoader->property("vehicleComponent").value<VehicleComponent*>() : nullptr;
                            return component ? component->name() : QString();
                        };
                        const auto clickFromOverview = [&](const QString& controlName, const QString& expectedComponent) {
                            QVERIFY2(clickButton(QStringLiteral("vehicleConfig_summary")), "Failed to click Overview button");
                            QVERIFY2(clickButton(controlName), qPrintable(controlName));
                            QTRY_COMPARE_WITH_TIMEOUT(openedComponentName(), expectedComponent, TestTimeout::shortMs());
                        };
                        QVERIFY_NO_FAILURE(clickFromOverview(QStringLiteral("vehicleSummary_tile_Sensors"), QStringLiteral("Sensors")));
                        QVERIFY_NO_FAILURE(clickFromOverview(QStringLiteral("vehicleSummary_card_Airframe"), QStringLiteral("Airframe")));

                        // An unset battery makes Battery the next component to set up
                        Fact* const cellCount = vehicle->parameterManager()->getParameter(ParameterManager::defaultComponentId, QStringLiteral("BAT1_N_CELLS"));
                        QVERIFY_NO_FAILURE(setVehicleParameter(cellCount, 0));
                        QVERIFY_NO_FAILURE(clickFromOverview(QStringLiteral("vehicleSummary_continueSetup"), QStringLiteral("Battery")));

                        // -------------------------------------------------------------------------
                        // Click through each vehicle component, in English and Chinese
                        // -------------------------------------------------------------------------
                        clickThroughAllComponentsAllLocales(vehicle);
                    });
}

// With a full-parameter vehicle both dividers and all section headings show; searching hides the dividers and the
// headings of sections with no match.
void PX4VehicleConfigUITest::_testActuatorImageFollowsTheme()
{
    QVERIFY_NO_FAILURE(startUI());
    const auto closeWindow = qScopeGuard([this] { stopUI(); });
    auto* const provider = GeometryImage::VehicleGeometryImageProvider::instance();
    QCOMPARE(_engine->imageProvider(QStringLiteral("actuators")), provider);

    const QScopedValueRollback restoreGeometry(provider->actuators());
    provider->actuators() = {
        {ActuatorGeometry::Type::Motor, 1, QVector3D(1, 1, 0), ActuatorGeometry::SpinDirection::ClockWise},
        {ActuatorGeometry::Type::Motor, 2, QVector3D(-1, -1, 0), ActuatorGeometry::SpinDirection::CounterClockWise},
    };
    const auto render = [provider] { return provider->requestPixmap({}, nullptr, QSize(320, 240)).toImage(); };
    const auto theme = QGCPalette::globalTheme();
    const auto restoreTheme = qScopeGuard([theme] { QGCPalette::setGlobalTheme(theme); });
    const QImage original = render();
    QGCPalette::setGlobalTheme(theme == QGCPalette::Light ? QGCPalette::Dark : QGCPalette::Light);
    QVERIFY(render() != original);
}

void PX4VehicleConfigUITest::_testSidebarDividers()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* /*vehicle*/) {
                        QVERIFY_NO_FAILURE(navigateToConfigureView());

                        QQuickItem* const summaryDivider = findItem(_rootItem, QStringLiteral("vehicleConfig_summaryDivider"));
                        QQuickItem* const componentsDivider = findItem(_rootItem, QStringLiteral("vehicleConfig_componentsDivider"));
                        QVERIFY(summaryDivider);
                        QVERIFY(componentsDivider);
                        QTRY_VERIFY(summaryDivider->isVisible());
                        QTRY_VERIFY(componentsDivider->isVisible());

                        QQuickItem* const matchingHeading = findVisibleItem(_rootItem, QStringLiteral("vehicleConfig_section_Safety"));
                        QQuickItem* const otherHeading = findVisibleItem(_rootItem, QStringLiteral("vehicleConfig_section_Control"));
                        QVERIFY(matchingHeading);
                        QVERIFY(otherHeading);

                        QQuickItem* const searchField = findVisibleItem(_rootItem, QStringLiteral("vehicleConfig_searchField"));
                        QVERIFY(searchField);
                        searchField->setProperty("text", QStringLiteral("geofence"));
                        QTRY_VERIFY(!summaryDivider->isVisible());
                        QTRY_VERIFY(!componentsDivider->isVisible());
                        QTRY_VERIFY(!otherHeading->isVisible());
                        QVERIFY(matchingHeading->isVisible());

                        searchField->setProperty("text", QString());
                        QTRY_VERIFY(summaryDivider->isVisible());
                        QTRY_VERIFY(componentsDivider->isVisible());
                        QTRY_VERIFY(otherHeading->isVisible());
                    });
}

// Search matches a component on its keywords as well as its name.
void PX4VehicleConfigUITest::_testSearchMatchesComponentKeywords()
{
    runWithMockLink(
        [] { return MockLink::startPX4MockLink(); },
        [&](QPointer<MockLink> /*mockLink*/, Vehicle* /*vehicle*/) {
            QVERIFY_NO_FAILURE(navigateToConfigureView());

            QQuickItem* const searchField = findVisibleItem(_rootItem, QStringLiteral("vehicleConfig_searchField"));
            QVERIFY(searchField);

            const QList<QPair<QString, QString>> queryToComponent = {
                {QStringLiteral("loiter"), QStringLiteral("vehicleConfig_comp_Return&Land")}, {QStringLiteral("obstacle"), QStringLiteral("vehicleConfig_comp_Collision")},
                {QStringLiteral("dshot"), QStringLiteral("vehicleConfig_comp_ESC")},          {QStringLiteral("voltage"), QStringLiteral("vehicleConfig_comp_Battery")},
                {QStringLiteral("geofence"), QStringLiteral("vehicleConfig_comp_Failsafes")},
            };
            for (const auto& [query, componentName] : queryToComponent) {
                searchField->setProperty("text", query);
                QQuickItem* const componentButton = findItem(_rootItem, componentName);
                QVERIFY2(componentButton, qPrintable(componentName));
                QTRY_VERIFY2(componentButton->isVisible(), qPrintable(query));
                QQuickItem* const tuningButton = findItem(_rootItem, QStringLiteral("vehicleConfig_comp_PIDTuning"));
                QVERIFY(tuningButton);
                QTRY_VERIFY2(!tuningButton->isVisible(), qPrintable(query));
            }

            searchField->setProperty("text", QString());
        });
}

// Just below the width where the sidebar hides, the page gets its space: the sidebar covers the page only while it is
// open, and the rows keep their cells below their title.
void PX4VehicleConfigUITest::_testNarrowViewHidesSidebar()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* /*vehicle*/) {
                        QVERIFY_NO_FAILURE(navigateToConfigureView());
                        QQuickItem* const sidebar = findVisibleItem(_rootItem, QStringLiteral("vehicleConfig_sidebar"));
                        QVERIFY(sidebar);
                        QVERIFY(setWindowWidth(narrowViewWidth() - 1));
                        QVERIFY2(!sidebar->isVisible(), "Sidebar slides over the page when the view gets narrow");
                        const QQuickItem* const title = findVisibleItem(_rootItem, QStringLiteral("toolbar_drawerTitle"));
                        QVERIFY(title);
                        QCOMPARE(title->property("text").toString(), QStringLiteral("Overview"));

                        const auto openSidebar = [&] {
                            QVERIFY(clickButton(QStringLiteral("toolbar_sidebarButton")));
                            QTRY_VERIFY_WITH_TIMEOUT(sidebar->isVisible() && (sidebar->x() > 0), TestTimeout::shortMs());
                        };

                        QVERIFY_NO_FAILURE(openSidebar());
                        QVERIFY(clickSidebarButton(QStringLiteral("vehicleConfig_comp_Battery")));
                        QTRY_VERIFY_WITH_TIMEOUT(!sidebar->isVisible(), TestTimeout::shortMs());

                        const QQuickItem* const batteryRow = findVisibleItem(_rootItem, QStringLiteral("battery_row_battery2"));
                        QVERIFY(batteryRow);
                        QVERIFY2(batteryRow->property("_stacked").toBool(), "Cells are beside the row title");
                        QCOMPARE(title->property("text").toString(), QStringLiteral("Battery"));

                        QVERIFY_NO_FAILURE(openSidebar());
                        QVERIFY(clickItemFraction(QStringLiteral("vehicleConfig_sidebarScrim"), 0.9, 0.5));
                        QTRY_VERIFY_WITH_TIMEOUT(!sidebar->isVisible(), TestTimeout::shortMs());

                        // The shortcut is Android-only; enable it to drive the real key routing here.
                        QObject* const backShortcut = _window->findChild<QObject*>(QStringLiteral("androidBackShortcut"));
                        QVERIFY(backShortcut);
                        QVERIFY(backShortcut->setProperty("enabled", true));
                        _window->requestActivate();
                        QVERIFY(QTest::qWaitForWindowActive(_window, TestTimeout::mediumMs()));
                        QVERIFY_NO_FAILURE(openSidebar());
                        QTest::keyClick(_window, Qt::Key_Back);
                        QTRY_VERIFY_WITH_TIMEOUT(!sidebar->isVisible(), TestTimeout::shortMs());
                        QVERIFY2(!_window->property("_reentrantCloseGuard").toBool(), "Back with the sidebar open started the close checks");
                    });
}

// Cycle through the axis buttons on a PID tuning tab. Each click exercises
// the LineSeries remove/re-add path on GraphsView; qWait lets the polish pass run.
void PX4VehicleConfigUITest::_cycleAxisButtons(const QStringList& axisNames)
{
    for (const QString& name : axisNames) {
        const QString objectName = QStringLiteral("pidTuning_axisButton_") + name;
        QVERIFY2(findVisibleItem(_rootItem, objectName), qPrintable(QStringLiteral("Axis button not found: %1").arg(objectName)));
        QVERIFY2(clickButton(objectName), qPrintable(QStringLiteral("Failed to click axis button: %1").arg(objectName)));
        QTest::qWait(_pageDelay > 0 ? _pageDelay : 200);  // let the polish pass run
    }
}

void PX4VehicleConfigUITest::_testDisconnectWithPIDTuningOpen()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* /*vehicle*/) {
                        // -------------------------------------------------------------------------
                        // Navigate to Configure view and open the PID Tuning sidebar page
                        // -------------------------------------------------------------------------
                        QVERIFY_NO_FAILURE(navigateToConfigureView());

                        // PX4TuningComponent::name() returns "PID Tuning" -> objectName "vehicleConfig_comp_PIDTuning"
                        QVERIFY_NO_FAILURE(clickSidebarButton(QStringLiteral("vehicleConfig_comp_PIDTuning")));

                        QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("vehicleConfig_panelLoader")), "vehicleConfig_panelLoader not found after opening PID Tuning");

                        // -------------------------------------------------------------------------
                        // Rate Controller: Roll -> Pitch -> Yaw -> Roll
                        // -------------------------------------------------------------------------
                        QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("pidTuning_tab_RateController")), "Rate Controller tab not found");
                        QVERIFY2(clickButton(QStringLiteral("pidTuning_tab_RateController")), "Failed to click Rate Controller tab");
                        QTest::qWait(_pageDelay);
                        QVERIFY_NO_FAILURE(_cycleAxisButtons({QStringLiteral("Roll"), QStringLiteral("Pitch"), QStringLiteral("Yaw"), QStringLiteral("Roll")}));

                        // -------------------------------------------------------------------------
                        // Attitude Controller: Roll -> Pitch -> Yaw -> Roll
                        // -------------------------------------------------------------------------
                        QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("pidTuning_tab_AttitudeController")), "Attitude Controller tab not found");
                        QVERIFY2(clickButton(QStringLiteral("pidTuning_tab_AttitudeController")), "Failed to click Attitude Controller tab");
                        QTest::qWait(_pageDelay);
                        QVERIFY_NO_FAILURE(_cycleAxisButtons({QStringLiteral("Roll"), QStringLiteral("Pitch"), QStringLiteral("Yaw"), QStringLiteral("Roll")}));

                        // -------------------------------------------------------------------------
                        // Velocity Controller: Horizontal -> Vertical -> Horizontal
                        // -------------------------------------------------------------------------
                        QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("pidTuning_tab_VelocityController")), "Velocity Controller tab not found");
                        QVERIFY2(clickButton(QStringLiteral("pidTuning_tab_VelocityController")), "Failed to click Velocity Controller tab");
                        QTest::qWait(_pageDelay);
                        QVERIFY_NO_FAILURE(_cycleAxisButtons({QStringLiteral("Horizontal"), QStringLiteral("Vertical"), QStringLiteral("Horizontal")}));

                        // -------------------------------------------------------------------------
                        // Position Controller: Horizontal -> Vertical -> Horizontal
                        // -------------------------------------------------------------------------
                        QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("pidTuning_tab_PositionController")), "Position Controller tab not found");
                        QVERIFY2(clickButton(QStringLiteral("pidTuning_tab_PositionController")), "Failed to click Position Controller tab");
                        QTest::qWait(_pageDelay);
                        QVERIFY_NO_FAILURE(_cycleAxisButtons({QStringLiteral("Horizontal"), QStringLiteral("Vertical"), QStringLiteral("Horizontal")}));
                    });
}
