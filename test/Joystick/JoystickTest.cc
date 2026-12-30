#include "JoystickTest.h"

#include <memory>

#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QSettings>
#include <QtQml/QQmlComponent>
#include <QtQuick/QQuickItem>
#include <QtTest/QSignalSpy>

#include "Joystick.h"
#include "JoystickSDL.h"
#include "JoystickSettings.h"
#include "SDLJoystick.h"
#include "StubJoystick.h"

namespace {

using ButtonLabels = QMap<int, QString>;

std::unique_ptr<QQuickItem> createButtonAssignmentEditor(Joystick* joystick, QString& error)
{
    QQmlComponent component(UnitTest::sharedQmlEngine(), QUrl(QStringLiteral("qrc:/qml/QGroundControl/VehicleSetup/JoystickComponentButtons.qml")));
    std::unique_ptr<QObject> object(component.createWithInitialProperties({
        {QStringLiteral("joystick"), QVariant::fromValue<QObject*>(joystick)},
        {QStringLiteral("controller"), QVariant::fromValue<QObject*>(nullptr)},
    }));
    error = component.errorString();

    auto* const item = qobject_cast<QQuickItem*>(object.get());
    if (!item) {
        return {};
    }
    (void) object.release();
    return std::unique_ptr<QQuickItem>(item);
}

// Walks visual children because Repeater delegates are not QObject children of the editor.
QList<QQuickItem*> findButtonEditorItems(QQuickItem* root, const QString& objectName)
{
    QList<QQuickItem*> found;
    if (root->objectName() == objectName) {
        found.append(root);
    }
    const QList<QQuickItem*> children = root->childItems();
    for (QQuickItem* child : children) {
        found.append(findButtonEditorItems(child, objectName));
    }
    return found;
}

QQuickItem* findButtonEditorItem(QQuickItem* root, const QString& objectName)
{
    return findButtonEditorItems(root, objectName).value(0);
}

int buttonEditorComboFind(QQuickItem* combo, const QString& text)
{
    int index = -2;
    QMetaObject::invokeMethod(combo, "find", Q_RETURN_ARG(int, index), Q_ARG(QString, text));
    return index;
}

const QString kAssignmentRow = QStringLiteral("joystickButtons_assignmentRow");
const QString kActionButton = QStringLiteral("joystickButtons_actionButton");
const QString kRepeatCheckBox = QStringLiteral("joystickButtons_repeatCheckBox");
const QString kDeleteButton = QStringLiteral("joystickButtons_deleteButton");
const QString kNewButtonCombo = QStringLiteral("joystickButtons_newButtonCombo");
const QString kDetectButton = QStringLiteral("joystickButtons_detectButton");
const QString kAddButton = QStringLiteral("joystickButtons_addButton");

}  // namespace

void JoystickTest::initTestCase()
{
    UnitTest::initTestCase();
    QVERIFY(JoystickSDL::init());
}

void JoystickTest::cleanup()
{
    // Clear references before mock teardown — joysticks are managed by JoystickSDL::discover()'s
    // static 'previous' map and may be deleted when the mock device is removed.
    _discoveredJoysticks.clear();
    _mockJoystick.reset();
    for (const int instanceId : std::as_const(_virtualIds)) {
        SDLJoystick::destroyVirtualJoystick(instanceId);
    }
    _virtualIds.clear();
    // Flush the discovery cache so a later test can't be handed a cached joystick of the same name
    SDLJoystick::pumpEvents();
    (void) JoystickSDL::discover();
    UnitTest::cleanup();
}

JoystickSDL* JoystickTest::_findJoystickByInstanceId(int instanceId)
{
    for (Joystick* js : _discoveredJoysticks) {
        if (auto* sdlJs = qobject_cast<JoystickSDL*>(js)) {
            if (sdlJs->instanceId() == instanceId) {
                return sdlJs;
            }
        }
    }
    return nullptr;
}

JoystickSDL* JoystickTest::_discover(int instanceId)
{
    SDLJoystick::pumpEvents();
    _discoveredJoysticks = JoystickSDL::discover();
    return _findJoystickByInstanceId(instanceId);
}

JoystickSDL* JoystickTest::_createDiscovered(const QString& name, int axisCount, int buttonCount, int hatCount)
{
    _mockJoystick.reset(MockJoystick::create(name, axisCount, buttonCount, hatCount));
    return _mockJoystick ? _discover(_mockJoystick->instanceId()) : nullptr;
}

JoystickSDL* JoystickTest::_createVirtualGamepad(const QString& name, quint16 vendorId, quint16 productId)
{
    const int instanceId = SDLJoystick::createVirtualJoystick(name, 6, 8, 0, vendorId, productId, SDLJoystick::kSixAxisGamepadMask);
    if (instanceId < 0) {
        return nullptr;
    }
    _virtualIds.append(instanceId);
    return _discover(instanceId);
}

// Seeds a stored button action assignment as if it was saved by a previous session
void JoystickTest::_seedButtonActionSetting(const QString& joystickName, int buttonIndex, const QString& actionName)
{
    QSettings settings;
    settings.beginGroup(QStringLiteral("JoystickSettingsV2/%1").arg(joystickName));
    settings.beginGroup(QStringLiteral("JoystickButtonActionSettingsArray"));
    settings.beginGroup(QString::number(buttonIndex));
    settings.setValue(QStringLiteral("actionName"), actionName);
    settings.setValue(QStringLiteral("repeat"), false);
}

// Seeds a stored raw-joystick mode setting as if it was saved by a previous session
void JoystickTest::_seedRawJoystickSetting(const QString& joystickName, bool rawJoystick)
{
    QSettings settings;
    settings.beginGroup(JoystickSettings::settingsGroupName(joystickName));
    settings.setValue(QStringLiteral("rawJoystick"), rawJoystick);
}

//-----------------------------------------------------------------------------
// Discovery Tests
//-----------------------------------------------------------------------------
void JoystickTest::_discoverVirtualJoystickTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Test Controller"), 6, 16, 2);
    QVERIFY(js);
    QCOMPARE(js->name(), QStringLiteral("Test Controller"));
    // Virtual joysticks have vendor/product ID of 0
    QCOMPARE(js->vendorId(), static_cast<quint16>(0));
    QCOMPARE(js->productId(), static_cast<quint16>(0));
    QVERIFY(js->isVirtual());
    QCOMPARE(js->axisCount(), 6);
    // SDL3 adds virtual buttons for hats, so this is a minimum
    QVERIFY(js->buttonCount() >= 16);
}

void JoystickTest::_multipleJoysticksTest()
{
    auto mock1 = std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Controller 1"), 4, 12, 1));
    auto mock2 = std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Controller 2"), 6, 16, 1));
    QVERIFY(mock1->isValid());
    QVERIFY(mock2->isValid());
    QVERIFY(mock1->instanceId() != mock2->instanceId());
    JoystickSDL* js1 = _discover(mock1->instanceId());
    QVERIFY(_discoveredJoysticks.size() >= 2);
    JoystickSDL* js2 = _findJoystickByInstanceId(mock2->instanceId());
    QVERIFY(js1 != nullptr);
    QVERIFY(js2 != nullptr);
    QVERIFY(js1 != js2);
}

void JoystickTest::_discoverOffMainThreadTest()
{
    QVERIFY(_createDiscovered(QStringLiteral("Off Thread Controller"), 4, 8, 1));

    // A discovery would now drop the joystick
    _mockJoystick.reset();
    SDLJoystick::pumpEvents();

    expectLogMessage("Joystick.JoystickSDL", QtCriticalMsg, QRegularExpression(QStringLiteral("off the main thread")));
    QMap<QString, Joystick*> offThreadResult;
    const std::unique_ptr<QThread> thread(QThread::create([&offThreadResult]() { offThreadResult = JoystickSDL::discover(); }));
    thread->start();
    QVERIFY(thread->wait(TestTimeout::mediumMs()));
    verifyExpectedLogMessage();

    QCOMPARE(offThreadResult, _discoveredJoysticks);
}

//-----------------------------------------------------------------------------
// Axis Tests - Using MockJoystick to set values, verify SDL reads them
//-----------------------------------------------------------------------------
void JoystickTest::_readAxisValuesTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Axis Read Test"), 6, 16, 1);
    QVERIFY(js);
    // Open the joystick so we can read values (friend access)
    QVERIFY(js->_open());
    // Set axis values via mock
    QVERIFY(_mockJoystick->setAxis(0, 16000));
    QVERIFY(_mockJoystick->setAxis(1, -8000));
    QVERIFY(_mockJoystick->setAxis(2, 0));
    SDLJoystick::pumpEvents();
    // Update and read values (friend access to private methods)
    QVERIFY(js->_update());
    // Verify axis values match what we set
    QCOMPARE(js->_getAxisValue(0), 16000);
    QCOMPARE(js->_getAxisValue(1), -8000);
    QCOMPARE(js->_getAxisValue(2), 0);
    js->_close();
}

void JoystickTest::_axisUpdateDueTest()
{
    QVERIFY(!Joystick::_axisUpdateDue(39, 40));
    QVERIFY(Joystick::_axisUpdateDue(40, 40));
    QVERIFY(Joystick::_axisUpdateDue(41, 40));
}

void JoystickTest::_placeholderAxisValuesNotSignalledTest()
{
    StubJoystick joystick(QStringLiteral("Placeholder Values Test"), 1);
    joystick.axisValuesReported = false;
    QSignalSpy valuesSpy(&joystick, &Joystick::rawChannelValuesChanged);
    joystick._startPollingForConfiguration();

    // The second check means that the first axis update is over
    QTRY_VERIFY_WITH_TIMEOUT(joystick.axisValuesReportedChecks >= 2, TestTimeout::mediumMs());
    QCOMPARE(valuesSpy.count(), 0);

    joystick.axisValuesReported = true;
    QTRY_VERIFY_WITH_TIMEOUT(valuesSpy.count() > 0, TestTimeout::mediumMs());

    joystick._stopPollingForConfiguration();
}

//-----------------------------------------------------------------------------
// Button Tests
//-----------------------------------------------------------------------------
void JoystickTest::_readButtonStatesTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Button Read Test"), 4, 16, 1);
    QVERIFY(js);
    // SDL3 adds virtual buttons for hats, so check minimum button count
    QVERIFY(js->buttonCount() >= 16);
    QVERIFY(js->_open());
    const auto poll = [js] {
        SDLJoystick::pumpEvents();
        js->_update();
        js->_updateButtonEventStates(js->_buttonEventStates);
    };
    const auto& events = js->_buttonEventStates;
    poll();
    QCOMPARE(events[0], Joystick::ButtonEventNone);
    QCOMPARE(events[5], Joystick::ButtonEventNone);

    QVERIFY(_mockJoystick->pressButton(0));
    QVERIFY(_mockJoystick->pressButton(5));
    poll();
    QCOMPARE(events[0], Joystick::ButtonEventDownTransition);
    QCOMPARE(events[5], Joystick::ButtonEventDownTransition);
    QCOMPARE(events[1], Joystick::ButtonEventNone);

    QVERIFY(_mockJoystick->releaseButton(0));
    QVERIFY(_mockJoystick->releaseButton(5));
    poll();
    QCOMPARE(events[0], Joystick::ButtonEventUpTransition);
    QCOMPARE(events[5], Joystick::ButtonEventUpTransition);

    // A new press can arrive on the very next poll, with no idle sample in between.
    QVERIFY(_mockJoystick->pressButton(0));
    poll();
    QCOMPARE(events[0], Joystick::ButtonEventDownTransition);
    QCOMPARE(events[5], Joystick::ButtonEventNone);
    js->_close();
}

//-----------------------------------------------------------------------------
// Calibration Tests
//-----------------------------------------------------------------------------
void JoystickTest::_calibrationDataTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Calibration Test"), 6, 16, 1);
    QVERIFY(js);
    // Test default calibration values
    Joystick::AxisCalibration_t cal = js->getAxisCalibration(0);
    QCOMPARE(cal.min, Joystick::AxisMin);
    QCOMPARE(cal.max, Joystick::AxisMax);
    QCOMPARE(cal.center, 0);
    QCOMPARE(cal.reversed, false);
    // Every field of every axis reads back
    for (int axis = 0; axis < js->axisCount(); ++axis) {
        Joystick::AxisCalibration_t axisCal;
        axisCal.min = -32000 + axis * 100;
        axisCal.max = 32000 - axis * 100;
        axisCal.center = axis * 10;
        axisCal.reversed = (axis % 2 == 0);
        js->setAxisCalibration(axis, axisCal);
    }
    // Verify all calibrations persisted correctly
    for (int axis = 0; axis < js->axisCount(); ++axis) {
        Joystick::AxisCalibration_t axisCal = js->getAxisCalibration(axis);
        QCOMPARE(axisCal.min, -32000 + axis * 100);
        QCOMPARE(axisCal.max, 32000 - axis * 100);
        QCOMPARE(axisCal.center, axis * 10);
        QCOMPARE(axisCal.reversed, (axis % 2 == 0));
    }
}

void JoystickTest::_adjustRangeTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Adjust Range Test"), 6, 16, 1);
    QVERIFY(js);
    QVERIFY(js->_open());
    // Set up a known calibration
    Joystick::AxisCalibration_t cal;
    cal.min = -32767;
    cal.max = 32767;
    cal.center = 0;
    cal.reversed = false;
    js->setAxisCalibration(0, cal);
    // Test center value maps to 0
    QVERIFY(_mockJoystick->setAxis(0, 0));
    SDLJoystick::pumpEvents();
    QVERIFY(js->_update());
    QCOMPARE(js->_getAxisValue(0), 0);
    // Test extreme values
    QVERIFY(_mockJoystick->setAxis(0, Joystick::AxisMax));
    SDLJoystick::pumpEvents();
    QVERIFY(js->_update());
    QCOMPARE(js->_getAxisValue(0), Joystick::AxisMax);
    QVERIFY(_mockJoystick->setAxis(0, Joystick::AxisMin));
    SDLJoystick::pumpEvents();
    QVERIFY(js->_update());
    QCOMPARE(js->_getAxisValue(0), Joystick::AxisMin);

    cal.min = 0;
    cal.max = Joystick::AxisMax;
    cal.center = 0;
    cal.reversed = false;
    js->setAxisCalibration(0, cal);
    QVERIFY(qAbs(js->_adjustRange(0, cal) - 0.0f) < 0.0001f);
    QVERIFY(qAbs(js->_adjustRange(Joystick::AxisMax / 2, cal) - 0.5f) < 0.0001f);
    QVERIFY(qAbs(js->_adjustRange(Joystick::AxisMax, cal) - 1.0f) < 0.0001f);

    cal.min = Joystick::AxisMin;
    cal.max = 0;
    cal.center = 0;
    cal.reversed = true;
    js->setAxisCalibration(0, cal);
    QVERIFY(qAbs(js->_adjustRange(0, cal) - 0.0f) < 0.0001f);
    QVERIFY(qAbs(js->_adjustRange(Joystick::AxisMin / 2, cal) - 0.5f) < 0.0001f);
    QVERIFY(qAbs(js->_adjustRange(Joystick::AxisMin, cal) - 1.0f) < 0.0001f);

    js->_close();
}

void JoystickTest::_adjustRangeDeadbandTest_data()
{
    QTest::addColumn<int>("min");
    QTest::addColumn<int>("center");
    QTest::addColumn<int>("max");
    QTest::addColumn<bool>("reversed");
    QTest::addColumn<double>("deadbandPct");
    QTest::addColumn<int>("value");
    QTest::addColumn<float>("expected");

    QTest::newRow("no deadband") << -1000 << 0 << 1000 << false << 0.0 << 100 << 0.1f;
    QTest::newRow("center") << -1000 << 0 << 1000 << false << 20.0 << 0 << 0.0f;
    QTest::newRow("inside, above center") << -1000 << 0 << 1000 << false << 20.0 << 199 << 0.0f;
    QTest::newRow("inside, below center") << -1000 << 0 << 1000 << false << 20.0 << -199 << 0.0f;
    QTest::newRow("outside rescaled, above center") << -1000 << 0 << 1000 << false << 20.0 << 600 << 0.5f;
    QTest::newRow("outside rescaled, below center") << -1000 << 0 << 1000 << false << 20.0 << -600 << -0.5f;
    QTest::newRow("reversed") << -1000 << 0 << 1000 << true << 20.0 << 600 << -0.5f;
    QTest::newRow("largest deadband") << -1000 << 0 << 1000 << false << 50.0 << 500 << 0.0f;
    QTest::newRow("largest deadband, full travel") << -1000 << 0 << 1000 << false << 50.0 << 1000 << 1.0f;
    // Settings loaded from a file aren't range checked
    QTest::newRow("above the largest deadband") << -1000 << 0 << 1000 << false << 100.0 << 750 << 0.5f;
    // Each side is a percentage of its own travel
    QTest::newRow("off-center, short side") << -1000 << 500 << 1000 << false << 20.0 << 750 << 0.375f;
    QTest::newRow("off-center, long side") << -1000 << 500 << 1000 << false << 20.0 << 200 << 0.0f;
}

void JoystickTest::_adjustRangeDeadbandTest()
{
    QFETCH(const int, min);
    QFETCH(const int, center);
    QFETCH(const int, max);
    QFETCH(const bool, reversed);
    QFETCH(const double, deadbandPct);
    QFETCH(const int, value);
    QFETCH(const float, expected);

    StubJoystick joystick(QStringLiteral("Deadband Range Test"));
    Joystick::AxisCalibration_t cal;
    cal.min = min;
    cal.center = center;
    cal.max = max;
    cal.reversed = reversed;
    QCOMPARE_LT(qAbs(joystick._adjustRange(value, cal, deadbandPct) - expected), 0.0001f);
}

void JoystickTest::_deadbandPerFunctionTest()
{
    StubJoystick joystick(QStringLiteral("Deadband Function Test"), Joystick::maxAxisFunction);
    JoystickSettings* const settings = joystick.settings();
    const QMap<Joystick::AxisFunction_t, Fact*> deadbands = {
        {Joystick::rollFunction, settings->rollDeadbandPct()},
        {Joystick::pitchFunction, settings->pitchDeadbandPct()},
        {Joystick::yawFunction, settings->yawDeadbandPct()},
        {Joystick::throttleFunction, settings->throttleDeadbandPct()},
        {Joystick::pitchExtensionFunction, settings->pitchExtensionDeadbandPct()},
        {Joystick::rollExtensionFunction, settings->rollExtensionDeadbandPct()},
        {Joystick::additionalAxis1Function, settings->additionalAxis1DeadbandPct()},
        {Joystick::additionalAxis2Function, settings->additionalAxis2DeadbandPct()},
        {Joystick::additionalAxis3Function, settings->additionalAxis3DeadbandPct()},
        {Joystick::additionalAxis4Function, settings->additionalAxis4DeadbandPct()},
        {Joystick::additionalAxis5Function, settings->additionalAxis5DeadbandPct()},
        {Joystick::additionalAxis6Function, settings->additionalAxis6DeadbandPct()},
    };
    QCOMPARE(deadbands.count(), static_cast<qsizetype>(Joystick::maxAxisFunction));

    // Every function has its own axis and deadband, with the axis at 60% of its travel
    for (int function = 0; function < Joystick::maxAxisFunction; function++) {
        const auto axisFunction = static_cast<Joystick::AxisFunction_t>(function);
        joystick.axisValues.append(600);
        joystick.setAxisCalibration(function, {.min = -1000, .max = 1000});
        joystick._setJoystickAxisForAxisFunction(axisFunction, function);
        deadbands[axisFunction]->setRawValue(function + 1);
    }
    for (int function = 0; function < Joystick::maxAxisFunction; function++) {
        const auto axisFunction = static_cast<Joystick::AxisFunction_t>(function);
        const float deadband = (function + 1) / 100.0f;
        const float expected = (0.6f - deadband) / (1.0f - deadband);
        QVERIFY2(qAbs(joystick._axisFunctionValue(axisFunction) - expected) < 0.0001f, qPrintable(Joystick::axisFunctionToString(axisFunction)));
        QCOMPARE(joystick._axisFunctionRcOverridePwm(axisFunction), static_cast<uint16_t>(std::lround(1500.0f + (expected * 500.0f))));
    }
}

void JoystickTest::_adjustRangeToRcOverridePwmTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("RC Override PWM Test"), 6, 16, 1);
    QVERIFY(js);
    QVERIFY(js->_open());

    // Normal two-sided axis: center=0, min=AxisMin, max=AxisMax
    Joystick::AxisCalibration_t cal;
    cal.min = Joystick::AxisMin;
    cal.max = Joystick::AxisMax;
    cal.center = 0;
    cal.reversed = false;
    QCOMPARE(js->_adjustRangeToRcOverridePwm(0, cal), static_cast<uint16_t>(1500));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(Joystick::AxisMax, cal), static_cast<uint16_t>(2000));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(Joystick::AxisMin, cal), static_cast<uint16_t>(1000));

    // Reversed normal axis: directions flip, center stays at 1500
    cal.reversed = true;
    QCOMPARE(js->_adjustRangeToRcOverridePwm(0, cal), static_cast<uint16_t>(1500));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(Joystick::AxisMax, cal), static_cast<uint16_t>(1000));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(Joystick::AxisMin, cal), static_cast<uint16_t>(2000));

    // One-sided axis (e.g. trigger): center == min → output range 1000–2000; noise below center clamps to 1000
    cal.min = 0;
    cal.max = Joystick::AxisMax;
    cal.center = 0;
    cal.reversed = false;
    QCOMPARE(js->_adjustRangeToRcOverridePwm(0, cal), static_cast<uint16_t>(1000));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(Joystick::AxisMax, cal), static_cast<uint16_t>(2000));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(-100, cal), static_cast<uint16_t>(1000));  // below-center noise → clamped

    // One-sided axis (inverted trigger): center == max, reversed → output range 1000–2000; noise above center clamps to 1000
    cal.min = Joystick::AxisMin;
    cal.max = 0;
    cal.center = 0;
    cal.reversed = true;
    QCOMPARE(js->_adjustRangeToRcOverridePwm(0, cal), static_cast<uint16_t>(1000));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(Joystick::AxisMin, cal), static_cast<uint16_t>(2000));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(100, cal), static_cast<uint16_t>(1000));  // above-center noise → clamped

    js->_close();
}

//-----------------------------------------------------------------------------
// Error Handling Tests
//-----------------------------------------------------------------------------
void JoystickTest::_invalidIndexTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Invalid Index Test"), 4, 8, 0);
    QVERIFY(js);
    QVERIFY(js->_open());
    const int axisCount = js->axisCount();
    QVERIFY(axisCount > 0);
    QVERIFY(js->hasAxis(0));
    QVERIFY(js->hasAxis(axisCount - 1));
    QVERIFY(!js->hasAxis(axisCount));
    QVERIFY(!js->hasAxis(axisCount + 96));
    QVERIFY(!js->hasAxis(-1));
    QVERIFY(!js->hasAxis(-100));
    QVERIFY(js->hasButton(0));
    QVERIFY(js->hasButton(7));
    QVERIFY(!js->hasButton(100));
    QVERIFY(!js->hasButton(-1));
    QVERIFY(!js->hasButton(-100));
    QVERIFY(!js->_getButton(100));
    QVERIFY(!js->_getButton(-1));
    // An invalid axis calibration request returns the default calibration
    expectLogMessage("Joystick.Joystick", QtWarningMsg, QRegularExpression("Invalid axis index"));
    const Joystick::AxisCalibration_t cal = js->getAxisCalibration(100);
    verifyExpectedLogMessage();
    QCOMPARE(cal.min, Joystick::AxisMin);
    QCOMPARE(cal.max, Joystick::AxisMax);
    QCOMPARE(cal.center, 0);
    js->_close();
}

void JoystickTest::_zeroCapabilityJoystickTest()
{
    // Test joystick with minimum capabilities (1 axis, 1 button, 0 hats)
    auto minimalMock = std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Minimal Joystick"), 1, 1, 0));
    QVERIFY(minimalMock->isValid());
    JoystickSDL* js = _discover(minimalMock->instanceId());
    QVERIFY(js != nullptr);
    QVERIFY(js->axisCount() >= 1);
    QVERIFY(js->buttonCount() >= 1);
    QVERIFY(js->_open());
    // Test the single axis
    QVERIFY(minimalMock->setAxis(0, 16000));
    SDLJoystick::pumpEvents();
    QVERIFY(js->_update());
    QCOMPARE(js->_getAxisValue(0), 16000);
    // Test the single button
    QVERIFY(minimalMock->pressButton(0));
    SDLJoystick::pumpEvents();
    QVERIFY(js->_update());
    QVERIFY(js->_getButton(0));
    js->_close();
}

//-----------------------------------------------------------------------------
// Hot-plug Tests
//-----------------------------------------------------------------------------
void JoystickTest::_instanceIdReuseNameMismatchTest()
{
    JoystickSDL* cachedJoystick = _createDiscovered(QStringLiteral("Old Controller"), 4, 8, 1);
    QVERIFY(cachedJoystick);
    QPointer<QObject> staleGuard(cachedJoystick);

    // No rediscovery between removal and replacement: the old joystick must still be cached when its id is reused
    _mockJoystick.reset(MockJoystick::create(QStringLiteral("Replacement Controller"), 4, 8, 1));
    QVERIFY(_mockJoystick);
    cachedJoystick->setInstanceId(_mockJoystick->instanceId());

    JoystickSDL* discovered = _discover(_mockJoystick->instanceId());
    QVERIFY(discovered);
    QCOMPARE(discovered->name(), QStringLiteral("Replacement Controller"));
    QVERIFY(discovered != cachedJoystick);

    QVERIFY(UnitTest::waitForDeleted(staleGuard, TestTimeout::shortMs(), QStringLiteral("stale cached joystick after id/name mismatch")));
}

void JoystickTest::_staleCacheDeletedAfterRediscoverTest()
{
    JoystickSDL* discovered = _createDiscovered(QStringLiteral("Stale Cache Controller"), 4, 8, 1);
    QVERIFY(discovered);
    const int staleInstanceId = discovered->instanceId();
    QPointer<QObject> staleGuard(discovered);

    _mockJoystick.reset();
    QVERIFY(!_discover(staleInstanceId));

    QVERIFY(UnitTest::waitForDeleted(staleGuard, TestTimeout::shortMs(), QStringLiteral("stale cached joystick after rediscover")));
}

//-----------------------------------------------------------------------------
// Hat-to-Button Mapping Tests
//-----------------------------------------------------------------------------
void JoystickTest::_hatMutualExclusionTest()
{
    constexpr int HatIdxUp = 0;
    constexpr int HatIdxDown = 1;
    constexpr int HatIdxLeft = 2;
    constexpr int HatIdxRight = 3;
    JoystickSDL* js = _createDiscovered(QStringLiteral("Hat Mutual Exclusion Test"), 4, 8, 2);
    QVERIFY(js);
    QVERIFY(js->buttonCount() >= 8);
    QVERIFY(js->_open());
    // Set hat 0 to UP and verify via _getHat
    QVERIFY(_mockJoystick->setHat(0, Joystick::HatUp));
    SDLJoystick::pumpEvents();
    QVERIFY(js->_update());
    QVERIFY(js->_getHat(0, HatIdxUp));
    QVERIFY(!js->_getHat(0, HatIdxDown));
    // Set hat 0 to DOWN
    QVERIFY(_mockJoystick->setHat(0, Joystick::HatDown));
    SDLJoystick::pumpEvents();
    QVERIFY(js->_update());
    QVERIFY(js->_getHat(0, HatIdxDown));
    QVERIFY(!js->_getHat(0, HatIdxUp));
    // Test diagonal (UP and RIGHT)
    QVERIFY(_mockJoystick->setHat(0, Joystick::HatRightUp));
    SDLJoystick::pumpEvents();
    QVERIFY(js->_update());
    QVERIFY(js->_getHat(0, HatIdxUp));
    QVERIFY(js->_getHat(0, HatIdxRight));
    QVERIFY(!js->_getHat(0, HatIdxDown));
    QVERIFY(!js->_getHat(0, HatIdxLeft));
    // Test that hat 1 is independent
    QVERIFY(_mockJoystick->setHat(1, Joystick::HatLeft));
    SDLJoystick::pumpEvents();
    QVERIFY(js->_update());
    QVERIFY(js->_getHat(1, HatIdxLeft));
    // Hat 0 should still be diagonal
    QVERIFY(js->_getHat(0, HatIdxUp));
    QVERIFY(js->_getHat(0, HatIdxRight));
    // Center both hats
    QVERIFY(_mockJoystick->centerHat(0));
    QVERIFY(_mockJoystick->centerHat(1));
    SDLJoystick::pumpEvents();
    QVERIFY(js->_update());
    QVERIFY(!js->_getHat(0, HatIdxUp));
    QVERIFY(!js->_getHat(0, HatIdxDown));
    QVERIFY(!js->_getHat(0, HatIdxLeft));
    QVERIFY(!js->_getHat(0, HatIdxRight));
    QVERIFY(!js->_getHat(1, HatIdxLeft));
    js->_close();
}

//-----------------------------------------------------------------------------
// Button Action Tests
//-----------------------------------------------------------------------------
void JoystickTest::_buttonActionAssignmentTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Button Action Test"), 4, 16, 1);
    QVERIFY(js);
    // Test default button action is "No Action"
    QString defaultAction = js->getButtonAction(0);
    QCOMPARE(defaultAction, js->buttonActionNone());
    // Test setting a button action
    js->setButtonAction(0, QStringLiteral("Arm"));
    QCOMPARE(js->getButtonAction(0), QStringLiteral("Arm"));
    // Test setting action on different button
    js->setButtonAction(1, QStringLiteral("Disarm"));
    QCOMPARE(js->getButtonAction(1), QStringLiteral("Disarm"));
    // Verify first button action unchanged
    QCOMPARE(js->getButtonAction(0), QStringLiteral("Arm"));
    // Test clearing action
    js->setButtonAction(0, js->buttonActionNone());
    QCOMPARE(js->getButtonAction(0), js->buttonActionNone());
    // Test button repeat settings - must have action assigned first for repeat to work
    js->setButtonAction(2, QStringLiteral("Trigger Camera"));
    QVERIFY(!js->getButtonRepeat(2));  // Default is no repeat
    js->setButtonRepeat(2, true);
    QVERIFY(js->getButtonRepeat(2));
    js->setButtonRepeat(2, false);
    QVERIFY(!js->getButtonRepeat(2));
}

void JoystickTest::_buttonAssignmentEditorListsAssignedButtonsInOrderTest()
{
    JoystickSDL* const js = _createDiscovered(QStringLiteral("Assignment List"), 4, 8, 0);
    QVERIFY(js);
    js->setButtonAction(5, QStringLiteral("Arm"));
    js->setButtonAction(1, QStringLiteral("Disarm"));

    QString error;
    const auto editor = createButtonAssignmentEditor(js, error);
    QVERIFY2(editor, qPrintable(error));

    // Assigned behind the editor's back: the row must land between the existing ones
    js->setButtonAction(3, QStringLiteral("Trigger Camera"));

    const QList<std::pair<int, QString>> expected = {
        {1, QStringLiteral("Disarm")},
        {3, QStringLiteral("Trigger Camera")},
        {5, QStringLiteral("Arm")},
    };
    const QList<QQuickItem*> rows = findButtonEditorItems(editor.get(), kAssignmentRow);
    QCOMPARE(rows.count(), expected.count());
    for (int i = 0; i < expected.count(); i++) {
        QCOMPARE(rows[i]->property("buttonIndex").toInt(), expected[i].first);
        QQuickItem* const actionButton = findButtonEditorItem(rows[i], kActionButton);
        QVERIFY(actionButton);
        QCOMPARE(actionButton->property("text").toString(), expected[i].second);
    }

    QQuickItem* const newButtonCombo = findButtonEditorItem(editor.get(), kNewButtonCombo);
    QVERIFY(newButtonCombo);
    QCOMPARE(newButtonCombo->property("count").toInt(), js->buttonCount() - expected.count());
    for (const auto& assignment : expected) {
        QCOMPARE(buttonEditorComboFind(newButtonCombo, js->buttonLabelForType(assignment.first)), -1);
    }
}

void JoystickTest::_buttonAssignmentEditorAddAssignsSelectedButtonTest()
{
    JoystickSDL* const js = _createDiscovered(QStringLiteral("Assignment Add"), 4, 8, 0);
    QVERIFY(js);

    QString error;
    const auto editor = createButtonAssignmentEditor(js, error);
    QVERIFY2(editor, qPrintable(error));
    QVERIFY(findButtonEditorItems(editor.get(), kAssignmentRow).isEmpty());

    QQuickItem* const newButtonCombo = findButtonEditorItem(editor.get(), kNewButtonCombo);
    QQuickItem* const addButton = findButtonEditorItem(editor.get(), kAddButton);
    QVERIFY(newButtonCombo && addButton);

    constexpr int buttonIndex = 4;
    const QString action = QStringLiteral("Trigger Camera");
    QVERIFY(newButtonCombo->setProperty("currentIndex", buttonEditorComboFind(newButtonCombo, js->buttonLabelForType(buttonIndex))));
    QVERIFY(!addButton->isEnabled());
    QVERIFY(editor->setProperty("_newAction", action));
    QVERIFY(addButton->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(addButton, "click"));

    QCOMPARE(js->getButtonAction(buttonIndex), action);
    const QList<QQuickItem*> rows = findButtonEditorItems(editor.get(), kAssignmentRow);
    QCOMPARE(rows.count(), 1);
    QCOMPARE(rows[0]->property("buttonIndex").toInt(), buttonIndex);
    QCOMPARE(buttonEditorComboFind(newButtonCombo, js->buttonLabelForType(buttonIndex)), -1);
}

void JoystickTest::_buttonAssignmentEditorDetectSelectsPressedButtonTest()
{
    JoystickSDL* const js = _createDiscovered(QStringLiteral("Assignment Detect"), 4, 8, 0);
    QVERIFY(js);
    constexpr int assignedButton = 1;
    js->setButtonAction(assignedButton, QStringLiteral("Arm"));

    QString error;
    const auto editor = createButtonAssignmentEditor(js, error);
    QVERIFY2(editor, qPrintable(error));
    QQuickItem* const newButtonCombo = findButtonEditorItem(editor.get(), kNewButtonCombo);
    QQuickItem* const detectButton = findButtonEditorItem(editor.get(), kDetectButton);
    QVERIFY(newButtonCombo && detectButton);
    const QString initialText = newButtonCombo->property("currentText").toString();

    emit js->rawButtonPressedChanged(5, true);
    QCOMPARE(newButtonCombo->property("currentText").toString(), initialText);

    QVERIFY(QMetaObject::invokeMethod(detectButton, "click"));
    QVERIFY(detectButton->property("checked").toBool());

    // Neither a release nor a button that can't be added ends detection
    emit js->rawButtonPressedChanged(5, false);
    emit js->rawButtonPressedChanged(assignedButton, true);
    QVERIFY(detectButton->property("checked").toBool());
    QCOMPARE(newButtonCombo->property("currentText").toString(), initialText);

    emit js->rawButtonPressedChanged(5, true);
    QCOMPARE(newButtonCombo->property("currentText").toString(), js->buttonLabelForType(5));
    QVERIFY(!detectButton->property("checked").toBool());

    // Only the first press counts
    emit js->rawButtonPressedChanged(6, true);
    QCOMPARE(newButtonCombo->property("currentText").toString(), js->buttonLabelForType(5));

    // Freeing another button changes the list, but not the pick
    js->setButtonAction(assignedButton, js->buttonActionNone());
    QCOMPARE(newButtonCombo->property("currentText").toString(), js->buttonLabelForType(5));
}

void JoystickTest::_buttonAssignmentEditorDetectTimesOutTest()
{
    JoystickSDL* const js = _createDiscovered(QStringLiteral("Assignment Detect Timeout"), 4, 8, 0);
    QVERIFY(js);

    QString error;
    const auto editor = createButtonAssignmentEditor(js, error);
    QVERIFY2(editor, qPrintable(error));
    QQuickItem* const detectButton = findButtonEditorItem(editor.get(), kDetectButton);
    QVERIFY(detectButton);
    QVERIFY(editor->setProperty("_detectTimeoutMsecs", 50));

    QVERIFY(QMetaObject::invokeMethod(detectButton, "click"));
    QVERIFY(detectButton->property("checked").toBool());
    QVERIFY_TRUE_WAIT(!detectButton->property("checked").toBool(), TestTimeout::shortMs());
}

void JoystickTest::_buttonAssignmentEditorRowEditsApplyImmediatelyTest()
{
    JoystickSDL* const js = _createDiscovered(QStringLiteral("Assignment Edit"), 4, 8, 0);
    QVERIFY(js);
    constexpr int buttonIndex = 2;
    const QString repeatable = QStringLiteral("Step Zoom In");
    const QString nonRepeatable = QStringLiteral("Arm");
    js->setButtonAction(buttonIndex, repeatable);

    QString error;
    const auto editor = createButtonAssignmentEditor(js, error);
    QVERIFY2(editor, qPrintable(error));

    QQuickItem* const row = findButtonEditorItem(editor.get(), kAssignmentRow);
    QVERIFY(row);
    QQuickItem* const actionButton = findButtonEditorItem(row, kActionButton);
    QQuickItem* const repeatCheckBox = findButtonEditorItem(row, kRepeatCheckBox);
    QQuickItem* const deleteButton = findButtonEditorItem(row, kDeleteButton);
    QVERIFY(actionButton && repeatCheckBox && deleteButton);

    QVERIFY(repeatCheckBox->isVisible());
    QVERIFY(!repeatCheckBox->property("checked").toBool());
    QVERIFY(QMetaObject::invokeMethod(repeatCheckBox, "click"));
    QVERIFY(repeatCheckBox->property("checked").toBool());
    QVERIFY(js->getButtonRepeat(buttonIndex));

    js->setButtonAction(buttonIndex, nonRepeatable);
    QCOMPARE(js->getButtonAction(buttonIndex), nonRepeatable);
    QCOMPARE(actionButton->property("text").toString(), nonRepeatable);
    QVERIFY(!repeatCheckBox->isVisible());

    // Repeat was dropped with the non-repeatable action, so it must not come back checked
    js->setButtonAction(buttonIndex, repeatable);
    QCOMPARE(js->getButtonAction(buttonIndex), repeatable);
    QVERIFY(repeatCheckBox->isVisible());
    QVERIFY(!repeatCheckBox->property("checked").toBool());

    QQuickItem* const newButtonCombo = findButtonEditorItem(editor.get(), kNewButtonCombo);
    QVERIFY(newButtonCombo);
    QCOMPARE(buttonEditorComboFind(newButtonCombo, js->buttonLabelForType(buttonIndex)), -1);
    QCOMPARE(newButtonCombo->property("count").toInt(), js->buttonCount() - 1);

    QVERIFY(QMetaObject::invokeMethod(deleteButton, "click"));
    QCOMPARE(js->getButtonAction(buttonIndex), js->buttonActionNone());
    QVERIFY(findButtonEditorItems(editor.get(), kAssignmentRow).isEmpty());
    QCOMPARE(buttonEditorComboFind(newButtonCombo, js->buttonLabelForType(buttonIndex)), buttonIndex);
    QCOMPARE(newButtonCombo->property("count").toInt(), js->buttonCount());
}

void JoystickTest::_gamepadButtonLabelsTest_data()
{
    QTest::addColumn<QString>("type");
    QTest::addColumn<int>("buttonCount");
    QTest::addColumn<ButtonLabels>("labels");
    QTest::addColumn<QList<int>>("hiddenButtons");

    // As SDL's PS5 driver reports it: enough raw buttons to poll D-pad Up and Down, while Left and Right only come from the hat
    QTest::newRow("PS5")
        << QStringLiteral("ps5") << 13
        << ButtonLabels{{0, QStringLiteral("Cross")},       {1, QStringLiteral("Circle")},          {2, QStringLiteral("Square")},      {3, QStringLiteral("Triangle")},
                        {4, QStringLiteral("Create")},      {6, QStringLiteral("Options")},         {9, QStringLiteral("L1")},          {11, QStringLiteral("D-pad Up")},
                        {12, QStringLiteral("D-pad Down")}, {13, QStringLiteral("D-pad Up (hat)")}, {15, QStringLiteral("D-pad Left")}, {16, QStringLiteral("D-pad Right")},
                        {17, QStringLiteral("Hat 2 Up")},   {20, QStringLiteral("Hat 2 Right")}}
        << QList<int>{13, 14};
    // The whole D-pad is polled, and the mapping has nothing for button 15
    QTest::newRow("Missing button") << QStringLiteral("standard") << 16 << ButtonLabels{{14, QStringLiteral("D-pad Right")}, {19, QStringLiteral("D-pad Right (hat)")}}
                                    << QList<int>{15, 16, 17, 18, 19};
    // Too few raw buttons to poll the D-pad buttons, so the hat is the only source
    QTest::newRow("Xbox One") << QStringLiteral("xboxone") << 11
                              << ButtonLabels{{0, QStringLiteral("A")},         {4, QStringLiteral("View")},         {9, QStringLiteral("LB")},
                                              {11, QStringLiteral("D-pad Up")}, {14, QStringLiteral("D-pad Right")}, {15, QStringLiteral("Hat 2 Up")}}
                              << QList<int>{};
}

void JoystickTest::_gamepadButtonLabelsTest()
{
    QFETCH(const QString, type);
    QFETCH(const int, buttonCount);
    QFETCH(const ButtonLabels, labels);
    QFETCH(const QList<int>, hiddenButtons);

    _mockJoystick.reset(MockJoystick::create(QStringLiteral("Labels %1").arg(type), 6, buttonCount, 2));
    QVERIFY(_mockJoystick);
    const QString mapping =
        QStringLiteral(
            "%1,Labels %2,type:%2,a:b0,b:b1,x:b2,y:b3,back:b4,guide:b5,start:b6,leftstick:b7,rightstick:b8,"
            "leftshoulder:b9,rightshoulder:b10,dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,")
            .arg(_mockJoystick->guid(), type);
    QVERIFY(_mockJoystick->setMapping(mapping));

    // Never opened: the UI asks for names before polling starts
    JoystickSDL* const js = _discover(_mockJoystick->instanceId());
    QVERIFY(js);
    for (auto it = labels.cbegin(); it != labels.cend(); ++it) {
        QCOMPARE(js->buttonLabelForType(it.key()), it.value());
    }
    for (int button = 0; button < js->buttonCount(); button++) {
        QVERIFY2(js->hasButton(button) != hiddenButtons.contains(button), qPrintable(QString::number(button)));
    }

    // A hidden button can't be picked, but one assigned earlier stays listed
    if (!hiddenButtons.isEmpty()) {
        js->setButtonAction(hiddenButtons.last(), QStringLiteral("Arm"));
    }
    QString error;
    const auto editor = createButtonAssignmentEditor(js, error);
    QVERIFY2(editor, qPrintable(error));
    QCOMPARE(findButtonEditorItems(editor.get(), kAssignmentRow).count(), hiddenButtons.isEmpty() ? 0 : 1);
    QQuickItem* const newButtonCombo = findButtonEditorItem(editor.get(), kNewButtonCombo);
    QVERIFY(newButtonCombo);
    QCOMPARE(newButtonCombo->property("count").toInt(), js->buttonCount() - hiddenButtons.count());
}

void JoystickTest::_rawJoystickButtonLabelsTest()
{
    const QString name = QStringLiteral("Raw Labels");
    _seedRawJoystickSetting(name, true);
    JoystickSDL* const js = _createDiscovered(name, 4, 8, 1);
    QVERIFY(js);
    QCOMPARE(js->buttonLabelForType(0), QStringLiteral("Button 0"));
    QCOMPARE(js->buttonLabelForType(8), QStringLiteral("Hat 1 Up"));
    QVERIFY(js->hasButton(8));
}

void JoystickTest::_buttonAssignmentEditorFollowsJoystickChangeTest()
{
    auto largeMock = std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Assignment Large"), 4, 16, 0));
    auto smallMock = std::unique_ptr<MockJoystick>(MockJoystick::create(QStringLiteral("Assignment Small"), 4, 4, 0));
    QVERIFY(largeMock->isValid());
    QVERIFY(smallMock->isValid());
    JoystickSDL* const largeJs = _discover(largeMock->instanceId());
    JoystickSDL* const smallJs = _findJoystickByInstanceId(smallMock->instanceId());
    QVERIFY(largeJs && smallJs);
    largeJs->setButtonAction(0, QStringLiteral("Arm"));
    // Beyond the small joystick's button count
    largeJs->setButtonAction(12, QStringLiteral("Disarm"));
    smallJs->setButtonAction(2, QStringLiteral("Trigger Camera"));

    QString error;
    const auto editor = createButtonAssignmentEditor(largeJs, error);
    QVERIFY2(editor, qPrintable(error));
    QCOMPARE(findButtonEditorItems(editor.get(), kAssignmentRow).count(), 2);

    QVERIFY(editor->setProperty("joystick", QVariant::fromValue<QObject*>(smallJs)));

    const QList<QQuickItem*> rows = findButtonEditorItems(editor.get(), kAssignmentRow);
    QCOMPARE(rows.count(), 1);
    QCOMPARE(rows[0]->property("buttonIndex").toInt(), 2);
    QQuickItem* const actionButton = findButtonEditorItem(rows[0], kActionButton);
    QVERIFY(actionButton);
    QCOMPARE(actionButton->property("text").toString(), QStringLiteral("Trigger Camera"));
    QQuickItem* const newButtonCombo = findButtonEditorItem(editor.get(), kNewButtonCombo);
    QVERIFY(newButtonCombo);
    QCOMPARE(newButtonCombo->property("count").toInt(), smallJs->buttonCount() - 1);
}

// Regression test for #13918: stored button assignments whose action is not in the
// currently-available actions list (e.g. flight-mode actions saved while a vehicle was
// connected) must NOT be scrubbed when the joystick is created without a vehicle. The
// available flight modes can change dynamically (standard modes protocol), so the
// assignment is kept and availability is checked at button press time.
void JoystickTest::_buttonActionUnknownActionPreservedTest()
{
    const QString joystickName = QStringLiteral("Unknown Action Test");
    const QString settingsGroup = QStringLiteral("JoystickSettingsV2/%1").arg(joystickName);
    const QString buttonArrayGroup = QStringLiteral("JoystickButtonActionSettingsArray");
    const QString actionNameKey = QStringLiteral("actionName");

    // "Position" is a vehicle flight-mode action: only available when a vehicle is active.
    const QString knownAction1 = QStringLiteral("Arm");
    const QString vehicleOnlyAction = QStringLiteral("Position");
    const QString knownAction2 = QStringLiteral("Disarm");

    // Seed settings as if a previous session assigned three buttons while a vehicle was connected
    _seedButtonActionSetting(joystickName, 0, knownAction1);
    _seedButtonActionSetting(joystickName, 1, vehicleOnlyAction);
    _seedButtonActionSetting(joystickName, 2, knownAction2);

    // Create the joystick with no active vehicle: flight-mode actions are not in the available list
    JoystickSDL* js = _createDiscovered(joystickName, 4, 16, 1);
    QVERIFY(js);

    // Known actions must be assigned in memory
    QCOMPARE(js->getButtonAction(0), knownAction1);
    QCOMPARE(js->getButtonAction(2), knownAction2);

    // The vehicle-only action assignment must be kept even though the action is not
    // currently available. It becomes usable once a vehicle provides that flight mode.
    QCOMPARE(js->getButtonAction(1), vehicleOnlyAction);

    // The assigned action must also be added to the available actions list so the button
    // assignment combo in the UI always shows the real assignment.
    QVERIFY(js->assignableActionTitles().contains(vehicleOnlyAction));

    // The available list is rebuilt on vehicle and flight mode changes; assignment and list entry must survive
    js->_buildAvailableButtonsActionList(nullptr);
    QCOMPARE(js->getButtonAction(1), vehicleOnlyAction);
    QVERIFY(js->assignableActionTitles().contains(vehicleOnlyAction));

    // THE BUG (#13918): neither loading nor a full save cycle (clear, then rewrite from memory) may
    // delete the stored assignment for the vehicle-only action
    const auto storedAction = [&]() {
        QSettings settings;
        settings.beginGroup(settingsGroup);
        settings.beginGroup(buttonArrayGroup);
        settings.beginGroup(QStringLiteral("1"));
        return settings.value(actionNameKey).toString();
    };
    QCOMPARE(storedAction(), vehicleOnlyAction);
    js->_saveFromCalibrationDataIntoSettings();
    QCOMPARE(storedAction(), vehicleOnlyAction);
}

void JoystickTest::_renamedButtonActionConvertedTest_data()
{
    QTest::addColumn<QString>("oldName");
    QTest::addColumn<QString>("newName");

    QTest::newRow("Center") << QStringLiteral("Gimbal Center") << QStringLiteral("Gimbal Look Forward");
    QTest::newRow("Yaw Lock") << QStringLiteral("Gimbal Yaw Lock") << QStringLiteral("Gimbal Hold Heading");
    QTest::newRow("Yaw Follow") << QStringLiteral("Gimbal Yaw Follow") << QStringLiteral("Gimbal Follow Vehicle");
}

// An assignment saved under an action's old name must still reach the renamed action, not linger as an unknown one
void JoystickTest::_renamedButtonActionConvertedTest()
{
    QFETCH(const QString, oldName);
    QFETCH(const QString, newName);

    const QString joystickName = QStringLiteral("Renamed Action Test");
    _seedButtonActionSetting(joystickName, 1, oldName);

    JoystickSDL* const js = _createDiscovered(joystickName, 4, 8, 0);
    QVERIFY(js);
    QCOMPARE(js->getButtonAction(1), newName);
    QCOMPARE(js->assignableActionTitles().count(newName), 1);
    QVERIFY(!js->assignableActionTitles().contains(oldName));

    QSettings settings;
    QCOMPARE(settings.value(QStringLiteral("JoystickSettingsV2/%1/JoystickButtonActionSettingsArray/1/actionName").arg(joystickName)).toString(), newName);
}

//-----------------------------------------------------------------------------
// Raw Joystick Mode Tests (#11017)
//-----------------------------------------------------------------------------

// A known RC transmitter defaults to raw joystick mode even when SDL reports a gamepad.
void JoystickTest::_rcTransmitterForcedRawModeTest()
{
    JoystickSDL* js = _createVirtualGamepad(kVirtualRCRadioName, kVirtualRCRadioVendor, kVirtualRCRadioProduct);
    QVERIFY(js);
    QVERIFY(js->gamepadMappingAvailable());
    QVERIFY(js->rawJoystickMode());
    QVERIFY(!js->isGamepad());
    QVERIFY(js->requiresCalibration());
    QCOMPARE(js->axisCount(), 6);

    // The list decision is pinned at first discovery so later stored state (e.g. button
    // assignments made in raw mode) can't be mistaken for legacy gamepad settings
    QSettings settings;
    settings.beginGroup(JoystickSettings::settingsGroupName(kVirtualRCRadioName));
    QVERIFY(settings.contains(JoystickSettings::rawJoystickName));
    QVERIFY(settings.value(JoystickSettings::rawJoystickName).toBool());
}

// Setting the per-device rawJoystick override recreates the joystick through the raw joystick
// path, and clearing it recreates it through the gamepad path again
void JoystickTest::_rawJoystickUserOverrideTest()
{
    const QString name = QStringLiteral("Override Gamepad");
    QPointer<JoystickSDL> gamepadJs = _createVirtualGamepad(name);
    QVERIFY(gamepadJs != nullptr);
    const int instanceId = gamepadJs->instanceId();
    QVERIFY(gamepadJs->gamepadMappingAvailable());
    QVERIFY(gamepadJs->isGamepad());
    QVERIFY(!gamepadJs->rawJoystickMode());
    QVERIFY(!gamepadJs->requiresCalibration());

    _seedRawJoystickSetting(name, true);

    QPointer<JoystickSDL> rawJs = _discover(instanceId);
    QVERIFY(rawJs != nullptr);
    QVERIFY(rawJs.data() != gamepadJs.data());
    QVERIFY(rawJs->gamepadMappingAvailable());
    QVERIFY(rawJs->rawJoystickMode());
    QVERIFY(!rawJs->isGamepad());
    QVERIFY(rawJs->requiresCalibration());
    QCOMPARE(rawJs->axisCount(), 6);

    _seedRawJoystickSetting(name, false);

    JoystickSDL* gamepadAgainJs = _discover(instanceId);
    QVERIFY(gamepadAgainJs != nullptr);
    QVERIFY(gamepadAgainJs != rawJs.data());
    QVERIFY(gamepadAgainJs->isGamepad());
    QVERIFY(!gamepadAgainJs->rawJoystickMode());
}

// Each row is stored state that keeps a listed RC transmitter in gamepad mode: an explicit setting beats the
// built-in VID:PID list, and a calibration or button assignment made before the list existed was made against
// the gamepad axis/button layout. The decision is pinned so clearing that state can't flip the device to raw.
void JoystickTest::_rawJoystickStoredStateKeepsGamepadModeTest_data()
{
    QTest::addColumn<QString>("key");
    QTest::addColumn<QVariant>("value");

    QTest::newRow("explicit override") << QString::fromLatin1(JoystickSettings::rawJoystickName) << QVariant(false);
    QTest::newRow("calibrated") << QString::fromLatin1(JoystickSettings::calibratedName) << QVariant(true);
    QTest::newRow("button assigned") << QStringLiteral("%1/0/actionName").arg(JoystickSettings::buttonActionArrayGroup) << QVariant(QStringLiteral("Arm"));
}

void JoystickTest::_rawJoystickStoredStateKeepsGamepadModeTest()
{
    QFETCH(QString, key);
    QFETCH(QVariant, value);
    const QString name = kVirtualRCRadioName;
    {
        QSettings settings;
        settings.beginGroup(JoystickSettings::settingsGroupName(name));
        settings.setValue(key, value);
        if (key == QLatin1StringView(JoystickSettings::calibratedName)) {
            // A calibration without its control axes is reset
            for (const int axis : {Joystick::rollFunction, Joystick::pitchFunction, Joystick::yawFunction, Joystick::throttleFunction}) {
                settings.setValue(QStringLiteral("JoystickAxisSettingsArray/%1/function").arg(axis), axis);
            }
        }
    }

    JoystickSDL* js = _createVirtualGamepad(name, kVirtualRCRadioVendor, kVirtualRCRadioProduct);
    QVERIFY(js);
    QCOMPARE(js->name(), name);
    QVERIFY(js->gamepadMappingAvailable());
    QVERIFY(!js->rawJoystickMode());
    QVERIFY(js->isGamepad());

    QSettings settings;
    settings.beginGroup(JoystickSettings::settingsGroupName(name));
    QVERIFY(settings.contains(JoystickSettings::rawJoystickName));
    QVERIFY(!settings.value(JoystickSettings::rawJoystickName).toBool());
}

UT_REGISTER_TEST(JoystickTest)
