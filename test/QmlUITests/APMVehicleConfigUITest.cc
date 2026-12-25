#include "APMVehicleConfigUITest.h"

#include <QtCore/QPointer>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "Fact.h"
#include "MockConfiguration.h"
#include "MockLink.h"
#include "ParameterManager.h"
#include "Vehicle.h"

UT_REGISTER_TEST(APMVehicleConfigUITest)

void APMVehicleConfigUITest::init()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    VehicleConfigUITestBase::init();
}

// ---------------------------------------------------------------------------
// Shared implementation
// ---------------------------------------------------------------------------

void APMVehicleConfigUITest::_runNavigateVehicleConfig(const std::function<MockLink*()>& factory, const QString& vehicleName)
{
    runWithMockLink(factory, [&](QPointer<MockLink> /*mockLink*/, Vehicle* vehicle) {
        // -------------------------------------------------------------------------
        // Navigate to the Configure view
        // -------------------------------------------------------------------------
        QVERIFY_NO_FAILURE(navigateToConfigureView());

        // -------------------------------------------------------------------------
        // Click Summary
        // -------------------------------------------------------------------------
        QVERIFY2(clickButton(QStringLiteral("vehicleConfig_summary")), qPrintable(QStringLiteral("%1: Failed to click Summary button").arg(vehicleName)));
        QTest::qWait(_viewDelay);

        // -------------------------------------------------------------------------
        // Click through each vehicle component, in English and Chinese
        // -------------------------------------------------------------------------
        clickThroughAllComponentsAllLocales(vehicle, vehicleName);
    });
}

// ---------------------------------------------------------------------------
// Per-vehicle-type test slots
// ---------------------------------------------------------------------------

void APMVehicleConfigUITest::_testArduCopter_data()
{
    QTest::addColumn<QVersionNumber>("firmwareVersion");

    // ArduPilot 4.7 renamed and rescaled many Copter parameters, so the pages must find either set
    QTest::newRow("newest") << QVersionNumber();
    QTest::newRow("oldest supported") << QVersionNumber(4, 5, 0);
}

void APMVehicleConfigUITest::_testArduCopter()
{
    QFETCH(QVersionNumber, firmwareVersion);

    _runNavigateVehicleConfig(
        [firmwareVersion] {
            auto* mockConfig = new MockConfiguration(QStringLiteral("ArduCopter MockLink"));
            mockConfig->setFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);
            mockConfig->setVehicleType(MAV_TYPE_QUADROTOR);
            mockConfig->setFirmwareVersion(firmwareVersion);
            return MockLink::startMockLink(mockConfig);
        },
        QStringLiteral("ArduCopter"));
}

void APMVehicleConfigUITest::_testArduPlane()
{
    _runNavigateVehicleConfig([] { return MockLink::startAPMArduPlaneMockLink(); }, QStringLiteral("ArduPlane"));
}

void APMVehicleConfigUITest::_testArduSub()
{
    _runNavigateVehicleConfig([] { return MockLink::startAPMArduSubMockLink(); }, QStringLiteral("ArduSub"));
}

void APMVehicleConfigUITest::_testArduRover()
{
    _runNavigateVehicleConfig([] { return MockLink::startAPMArduRoverMockLink(); }, QStringLiteral("ArduRover"));
}

void APMVehicleConfigUITest::_testArduSubMotorSlidersEnabledWhenArmed()
{
    runWithMockLink([] { return MockLink::startAPMArduSubMockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* vehicle) {
                        QVERIFY_NO_FAILURE(navigateToConfigureView());
                        QVERIFY_NO_FAILURE(clickSidebarButton(QStringLiteral("vehicleConfig_comp_Motors")));

                        QQuickItem* sliders = findVisibleItem(_rootItem, QStringLiteral("apmSubMotor_sliders"));
                        QVERIFY2(sliders, "ArduSub motor sliders not found");
                        QVERIFY(!sliders->isEnabled());

                        vehicle->setArmed(true, false /* showError */);
                        QTRY_VERIFY_WITH_TIMEOUT(vehicle->armed(), TestTimeout::longMs());
                        QTRY_VERIFY_WITH_TIMEOUT(sliders->isEnabled(), TestTimeout::mediumMs());
                    });
}

// The roll/pitch sensitivity slider writes ATC_RAT_RLL_P, and its value is copied to the other roll and pitch rate gains.
// A change to ATC_RAT_RLL_P made elsewhere, such as AutoTune saving its gains, must leave them alone, even after a drag
// that ended where it started and so wrote nothing.
void APMVehicleConfigUITest::_testArduCopterTuningSliderSetsLinkedGains()
{
    runWithMockLink([] { return MockLink::startAPMArduCopterMockLink(); },
                    [&](QPointer<MockLink> /*mockLink*/, Vehicle* vehicle) {
                        navigateToConfigureView();
                        if (QTest::currentTestFailed()) {
                            return;
                        }
                        clickSidebarButton(QStringLiteral("vehicleConfig_comp_Tuning"));
                        if (QTest::currentTestFailed()) {
                            return;
                        }

                        QQuickItem* slider = findVisibleItem(_rootItem, QStringLiteral("tuning_slider_ATC_RAT_RLL_P"), 3000);
                        QVERIFY2(slider, "Roll/pitch sensitivity slider not found");

                        ParameterManager* const parameterManager = vehicle->parameterManager();
                        const auto rawValue = [parameterManager](const char* name) {
                            return parameterManager->getParameter(ParameterManager::defaultComponentId, QLatin1String(name))->rawValue().toDouble();
                        };
                        // The gains are float parameters, so compare to float precision
                        const auto near = [](double value, double expected) { return qAbs(value - expected) < 1e-6; };
                        const double newGain = near(rawValue("ATC_RAT_RLL_P"), 0.2) ? 0.25 : 0.2;
                        // setValue() assigns from QML as a drag does, which unbinds the slider from the fact
                        const auto moveSlider = [slider](double value) { return QMetaObject::invokeMethod(slider, "setValue", Q_ARG(QVariant, value)); };

                        QVERIFY(moveSlider(newGain));

                        QTRY_VERIFY_WITH_TIMEOUT(near(rawValue("ATC_RAT_RLL_P"), newGain), 5000);
                        QTRY_VERIFY_WITH_TIMEOUT(near(rawValue("ATC_RAT_RLL_I"), newGain), 5000);
                        QTRY_VERIFY_WITH_TIMEOUT(near(rawValue("ATC_RAT_PIT_P"), newGain), 5000);
                        QTRY_VERIFY_WITH_TIMEOUT(near(rawValue("ATC_RAT_PIT_I"), newGain), 5000);

                        // The slider holds its write for a moment, so wait for its timer before changing the fact
                        QObject* updateTimer = nullptr;
                        for (QObject* child : slider->children()) {
                            if (child->inherits("QQmlTimer")) {
                                updateTimer = child;
                            }
                        }
                        QVERIFY2(updateTimer, "Slider update timer not found");

                        QVERIFY(moveSlider(newGain + 0.02));
                        QVERIFY(moveSlider(newGain));
                        QTRY_VERIFY_WITH_TIMEOUT(!updateTimer->property("running").toBool(), 5000);

                        const double otherGain = newGain + 0.05;
                        Fact* const rollP = parameterManager->getParameter(ParameterManager::defaultComponentId, QStringLiteral("ATC_RAT_RLL_P"));
                        QSignalSpy ackSpy(rollP, &Fact::vehicleUpdated);
                        QVERIFY(ackSpy.isValid());
                        rollP->setRawValue(otherGain);
                        QVERIFY(ackSpy.wait(TestTimeout::mediumMs()));

                        QVERIFY(near(rawValue("ATC_RAT_RLL_P"), otherGain));
                        QVERIFY(near(rawValue("ATC_RAT_RLL_I"), newGain));
                        QVERIFY(near(rawValue("ATC_RAT_PIT_P"), newGain));
                        QVERIFY(near(rawValue("ATC_RAT_PIT_I"), newGain));
                    });
}
