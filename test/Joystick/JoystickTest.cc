#include "JoystickTest.h"

#include <cmath>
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
#include "MockJoystick.h"
#include "QmlObjectListModel.h"
#include "SDLJoystick.h"
#include "WheelJoystick.h"

namespace {

using ButtonLabels = QMap<int, QString>;

QList<int> wheelAxisValues(int steering, int gas, int brake, int clutch = WheelJoystick::kPedalReleased)
{
    QList<int> values(WheelJoystick::kAxisCount, 0);
    values[WheelJoystick::kSteeringAxis] = steering;
    values[WheelJoystick::kGasAxis] = gas;
    values[WheelJoystick::kBrakeAxis] = brake;
    values[WheelJoystick::kClutchAxis] = clutch;
    return values;
}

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

//-----------------------------------------------------------------------------
// Button Tests
//-----------------------------------------------------------------------------
void JoystickTest::_readButtonStatesTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Button Read Test"), 4, 16, 1);
    QVERIFY(js);
    // SDL3 adds virtual buttons for hats, so check minimum button count
    QVERIFY(js->buttonCount() >= 16);
    // Open joystick (friend access)
    QVERIFY(js->_open());
    // Initially all buttons should be released
    js->_update();
    QVERIFY(!js->_getButton(0));
    QVERIFY(!js->_getButton(5));
    // Press some buttons
    QVERIFY(_mockJoystick->pressButton(0));
    QVERIFY(_mockJoystick->pressButton(5));
    SDLJoystick::pumpEvents();
    js->_update();
    // Verify buttons are pressed
    QVERIFY(js->_getButton(0));
    QVERIFY(js->_getButton(5));
    QVERIFY(!js->_getButton(1));  // Not pressed
    // Release buttons
    QVERIFY(_mockJoystick->releaseButton(0));
    QVERIFY(_mockJoystick->releaseButton(5));
    SDLJoystick::pumpEvents();
    js->_update();
    // Verify buttons are released
    QVERIFY(!js->_getButton(0));
    QVERIFY(!js->_getButton(5));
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
    QCOMPARE(cal.deadband, 0);
    QCOMPARE(cal.reversed, false);
    // Every field of every axis reads back
    for (int axis = 0; axis < js->axisCount(); ++axis) {
        Joystick::AxisCalibration_t axisCal;
        axisCal.min = -32000 + axis * 100;
        axisCal.max = 32000 - axis * 100;
        axisCal.center = axis * 10;
        axisCal.deadband = 500 + axis * 50;
        axisCal.reversed = (axis % 2 == 0);
        js->setAxisCalibration(axis, axisCal);
    }
    // Verify all calibrations persisted correctly
    for (int axis = 0; axis < js->axisCount(); ++axis) {
        Joystick::AxisCalibration_t axisCal = js->getAxisCalibration(axis);
        QCOMPARE(axisCal.min, -32000 + axis * 100);
        QCOMPARE(axisCal.max, 32000 - axis * 100);
        QCOMPARE(axisCal.center, axis * 10);
        QCOMPARE(axisCal.deadband, 500 + axis * 50);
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
    cal.deadband = 0;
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
    QVERIFY(qAbs(js->_adjustRange(0, cal, false) - 0.0f) < 0.0001f);
    QVERIFY(qAbs(js->_adjustRange(Joystick::AxisMax / 2, cal, false) - 0.5f) < 0.0001f);
    QVERIFY(qAbs(js->_adjustRange(Joystick::AxisMax, cal, false) - 1.0f) < 0.0001f);

    cal.min = Joystick::AxisMin;
    cal.max = 0;
    cal.center = 0;
    cal.reversed = true;
    js->setAxisCalibration(0, cal);
    QVERIFY(qAbs(js->_adjustRange(0, cal, false) - 0.0f) < 0.0001f);
    QVERIFY(qAbs(js->_adjustRange(Joystick::AxisMin / 2, cal, false) - 0.5f) < 0.0001f);
    QVERIFY(qAbs(js->_adjustRange(Joystick::AxisMin, cal, false) - 1.0f) < 0.0001f);

    js->_close();
}

void JoystickTest::_calibrationFromRecordedRangeTest_data()
{
    QTest::addColumn<int>("recordedMin");
    QTest::addColumn<int>("recordedMax");
    QTest::addColumn<int>("rest");
    QTest::addColumn<int>("expectedMin");
    QTest::addColumn<int>("expectedMax");
    QTest::addColumn<int>("expectedCenter");
    QTest::addColumn<bool>("expectedReversed");

    const int axisMin = Joystick::AxisMin;
    const int axisMax = Joystick::AxisMax;
    QTest::newRow("not moved keeps full range") << 0 << 1000 << 500 << axisMin << axisMax << 0 << false;
    QTest::newRow("two-sided") << -30000 << 30000 << 100 << -30000 << 30000 << 100 << false;
    QTest::newRow("pedal resting at min") << axisMin << axisMax << -32000 << axisMin << axisMax << axisMin << false;
    QTest::newRow("pedal resting at max") << axisMin << axisMax << 32000 << axisMin << axisMax << axisMax << true;
}

void JoystickTest::_calibrationFromRecordedRangeTest()
{
    QFETCH(int, recordedMin);
    QFETCH(int, recordedMax);
    QFETCH(int, rest);
    QFETCH(int, expectedMin);
    QFETCH(int, expectedMax);
    QFETCH(int, expectedCenter);
    QFETCH(bool, expectedReversed);

    const Joystick::AxisCalibration_t calibration = Joystick::_calibrationFromRecordedRange(recordedMin, recordedMax, rest);
    QCOMPARE(calibration.min, expectedMin);
    QCOMPARE(calibration.max, expectedMax);
    QCOMPARE(calibration.center, expectedCenter);
    QCOMPARE(calibration.reversed, expectedReversed);
}

void JoystickTest::_axisCalibrationTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Axis Calibration Test"), 3, 8, 0);
    QVERIFY(js);
    js->settings()->calibrated()->setRawValue(false);

    // Wheel on axis 0, a pedal resting at min on axis 1 and one resting at max on axis 2
    const QList<int> rest = {0, Joystick::AxisMin, Joystick::AxisMax};
    const QList<int> pressed = {Joystick::AxisMax, Joystick::AxisMax, Joystick::AxisMin};
    js->startAxisCalibration();
    QVERIFY(js->axisCalibrationActive());
    js->_recordAxisCalibrationValues({Joystick::AxisMin, Joystick::AxisMin, Joystick::AxisMax});
    js->_recordAxisCalibrationValues(pressed);
    js->_recordAxisCalibrationValues(rest);
    js->finishAxisCalibration();
    QVERIFY(!js->axisCalibrationActive());
    QVERIFY(js->settings()->calibrated()->rawValue().toBool());

    for (int axis = 0; axis < 3; axis++) {
        QCOMPARE(js->calibratedAxisValue(axis, rest), 0.0);
        QCOMPARE(js->calibratedAxisValue(axis, pressed), 1.0);
    }
    QVERIFY(js->axisCalibrationInfo(1).value("oneSided").toBool());
    QVERIFY(!js->axisCalibrationInfo(0).value("oneSided").toBool());

    // Calibration without any stick function assigned survives a reload
    js->_loadFromSettingsIntoCalibrationData();
    QVERIFY(js->settings()->calibrated()->rawValue().toBool());
    QCOMPARE(js->getAxisCalibration(2).center, static_cast<int>(Joystick::AxisMax));
    QVERIFY(js->getAxisCalibration(2).reversed);

    // Finishing without recorded values keeps the calibration
    js->startAxisCalibration();
    expectLogMessage("Joystick.Joystick", QtWarningMsg, QRegularExpression("No axis values recorded"));
    js->finishAxisCalibration();
    verifyExpectedLogMessage();
    QCOMPARE(js->calibratedAxisValue(1, pressed), 1.0);

    js->settings()->calibrated()->setRawValue(false);
}

void JoystickTest::_axisTrimTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Axis Trim Test"), 2, 8, 0);
    QVERIFY(js);
    js->settings()->calibrated()->setRawValue(true);

    const QList<int> centered = {0, 0};
    const QList<int> fullRight = {Joystick::AxisMax, 0};

    // Trim offsets the calibrated value, which stays within -1:1
    js->setAxisTrim(0, 0.1);
    QVERIFY(qAbs(js->calibratedAxisValue(0, centered) - 0.1) < 0.0001);
    QCOMPARE(js->calibratedAxisValue(0, fullRight), 1.0);

    // Trim is limited to its range
    js->setAxisTrim(0, 2.0);
    QCOMPARE(js->axisCalibrationInfo(0).value("trim").toFloat(), Joystick::kAxisTrimMax);

    // Trim is saved, and kept when the axes are calibrated again
    js->setAxisTrim(0, -0.05);
    js->_loadFromSettingsIntoCalibrationData();
    QVERIFY(qAbs(js->axisCalibrationInfo(0).value("trim").toDouble() + 0.05) < 0.0001);
    js->startAxisCalibration();
    js->_recordAxisCalibrationValues({Joystick::AxisMin, 0});
    js->_recordAxisCalibrationValues({Joystick::AxisMax, 0});
    js->_recordAxisCalibrationValues(centered);
    js->finishAxisCalibration();
    QVERIFY(qAbs(js->calibratedAxisValue(0, centered) + 0.05) < 0.0001);

    js->settings()->calibrated()->setRawValue(false);
}

void JoystickTest::_axisMixTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Axis Mix Test"), 4, 8, 0);
    QVERIFY(js);

    Joystick::AxisCalibration_t pedalCalibration;
    pedalCalibration.center = Joystick::AxisMin;
    js->setAxisCalibration(2, pedalCalibration);
    js->setAxisCalibration(3, pedalCalibration);

    const auto throttleFor = [js](int gas, int brake) { return js->axisMixPreview(Joystick::throttleFunction, {0, 0, gas, brake}); };

    // Gas minus brake: forward, stopped and reverse
    js->setAxisMixInputs(Joystick::throttleFunction, {WheelJoystick::mixInput(2, 1.0), WheelJoystick::mixInput(3, -1.0)});
    QCOMPARE(throttleFor(Joystick::AxisMax, Joystick::AxisMin), 1.0);
    QCOMPARE(throttleFor(Joystick::AxisMax, Joystick::AxisMax), 0.0);
    QCOMPARE(throttleFor(Joystick::AxisMin, Joystick::AxisMax), -1.0);

    // Weights are limited to their range and the sum to -1:1
    js->setAxisMixInputs(Joystick::throttleFunction, {WheelJoystick::mixInput(2, 5.0), WheelJoystick::mixInput(3, -1.0)});
    QCOMPARE(js->axisMixInputs(Joystick::throttleFunction).at(0).toMap().value("weight").toFloat(), Joystick::kAxisMixWeightMax);
    QCOMPARE(throttleFor(0, Joystick::AxisMin), 1.0);

    // Mixes are saved and reloaded
    js->setAxisMixInputs(Joystick::throttleFunction, {WheelJoystick::mixInput(2, 0.5), WheelJoystick::mixInput(3, -1.0)});
    js->_axisMixes.clear();
    js->_loadAxisMixSettings();
    QCOMPARE(js->axisMixInputs(Joystick::throttleFunction).count(), 2);
    QCOMPARE(throttleFor(Joystick::AxisMax, Joystick::AxisMin), 0.5);

    // Inputs on axes the joystick does not have are dropped
    expectLogMessage("Joystick.Joystick", QtWarningMsg, QRegularExpression("Invalid axis index"));
    js->setAxisMixInputs(Joystick::yawFunction, {WheelJoystick::mixInput(99, 1.0)});
    verifyExpectedLogMessage();
    QVERIFY(js->axisMixInputs(Joystick::yawFunction).isEmpty());

    // An empty mix leaves the function without input and clears the saved mix
    js->setAxisMixInputs(Joystick::throttleFunction, {});
    js->_loadAxisMixSettings();
    QVERIFY(js->axisMixInputs(Joystick::throttleFunction).isEmpty());
    QVERIFY(!js->_axisFunctionAvailable(Joystick::throttleFunction));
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
    cal.deadband = 0;
    cal.reversed = false;
    QCOMPARE(js->_adjustRangeToRcOverridePwm(0, cal, false), static_cast<uint16_t>(1500));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(Joystick::AxisMax, cal, false), static_cast<uint16_t>(2000));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(Joystick::AxisMin, cal, false), static_cast<uint16_t>(1000));

    // Reversed normal axis: directions flip, center stays at 1500
    cal.reversed = true;
    QCOMPARE(js->_adjustRangeToRcOverridePwm(0, cal, false), static_cast<uint16_t>(1500));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(Joystick::AxisMax, cal, false), static_cast<uint16_t>(1000));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(Joystick::AxisMin, cal, false), static_cast<uint16_t>(2000));

    // One-sided axis (e.g. trigger): center == min → output range 1000–2000; noise below center clamps to 1000
    cal.min = 0;
    cal.max = Joystick::AxisMax;
    cal.center = 0;
    cal.reversed = false;
    QCOMPARE(js->_adjustRangeToRcOverridePwm(0, cal, false), static_cast<uint16_t>(1000));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(Joystick::AxisMax, cal, false), static_cast<uint16_t>(2000));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(-100, cal, false), static_cast<uint16_t>(1000));  // below-center noise → clamped

    // One-sided axis (inverted trigger): center == max, reversed → output range 1000–2000; noise above center clamps to 1000
    cal.min = Joystick::AxisMin;
    cal.max = 0;
    cal.center = 0;
    cal.reversed = true;
    QCOMPARE(js->_adjustRangeToRcOverridePwm(0, cal, false), static_cast<uint16_t>(1000));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(Joystick::AxisMin, cal, false), static_cast<uint16_t>(2000));
    QCOMPARE(js->_adjustRangeToRcOverridePwm(100, cal, false), static_cast<uint16_t>(1000));  // above-center noise → clamped

    // Two-sided axis with deadband: value inside deadband maps to neutral (1500)
    cal.min = Joystick::AxisMin;
    cal.max = Joystick::AxisMax;
    cal.center = 0;
    cal.deadband = 10000;
    cal.reversed = false;
    QCOMPARE(js->_adjustRangeToRcOverridePwm(0, cal, true), static_cast<uint16_t>(1500));                  // center
    QCOMPARE(js->_adjustRangeToRcOverridePwm(5000, cal, true), static_cast<uint16_t>(1500));               // within deadband
    QCOMPARE(js->_adjustRangeToRcOverridePwm(Joystick::AxisMax, cal, true), static_cast<uint16_t>(2000));  // full positive
    QCOMPARE(js->_adjustRangeToRcOverridePwm(Joystick::AxisMin, cal, true), static_cast<uint16_t>(1000));  // full negative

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

// Tests using the reserved RC transmitter test VID:PID: SDL registers the synthesized
// gamepad mapping under the CRC-masked GUID (bus + VID:PID) and reports the mapping's name for any
// later device with the same ids, so these tests must agree on one name (kVirtualRCRadioName,
// shared through MockJoystick.h with every suite in the process)

// A device with a known RC transmitter VID:PID defaults to the raw joystick path even though
// SDL reports it as a gamepad. Uses the reserved test VID:PID so the test never couples to
// real hardware that may be attached.
void JoystickTest::_rcTransmitterForcedRawModeTest()
{
    JoystickSDL* js = _createVirtualGamepad(kVirtualRCRadioName, 0x0F0F, 0x0F0F);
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
    gamepadJs->setAxisMixInputs(Joystick::throttleFunction, {WheelJoystick::mixInput(1, 1.0)});
    QCOMPARE(gamepadJs->axisMixInputs(Joystick::throttleFunction).count(), 1);

    _seedRawJoystickSetting(name, true);

    QPointer<JoystickSDL> rawJs = _discover(instanceId);
    QVERIFY(rawJs != nullptr);
    QVERIFY(rawJs.data() != gamepadJs.data());
    QVERIFY(rawJs->gamepadMappingAvailable());
    QVERIFY(rawJs->rawJoystickMode());
    QVERIFY(!rawJs->isGamepad());
    QVERIFY(rawJs->requiresCalibration());
    QCOMPARE(rawJs->axisCount(), 6);
    // Mix inputs are axis indices of the gamepad layout, so the raw joystick starts without them
    QVERIFY(rawJs->axisMixInputs(Joystick::throttleFunction).isEmpty());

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
    }

    JoystickSDL* js = _createVirtualGamepad(name, 0x0F0F, 0x0F0F);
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

void JoystickTest::_axisAssignmentSaveLoadTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Wheel Assignment Test"), WheelJoystick::kAxisCount);
    QVERIFY(js != nullptr);
    js->settings()->calibrated()->setRawValue(true);

    // Steering drives roll directly while the pedals stay unassigned and only feed mixes
    js->_setJoystickAxisForAxisFunction(Joystick::rollFunction, WheelJoystick::kSteeringAxis);
    js->_saveFromCalibrationDataIntoSettings();
    js->_loadFromSettingsIntoCalibrationData();
    QCOMPARE(js->_getJoystickAxisForAxisFunction(Joystick::rollFunction), WheelJoystick::kSteeringAxis);
    QCOMPARE(js->_getAxisFunctionForJoystickAxis(WheelJoystick::kGasAxis), Joystick::maxAxisFunction);

    js->settings()->calibrated()->setRawValue(false);
}

void JoystickTest::_axisCalibrationCancelTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Wheel Calibration Cancel Test"), WheelJoystick::kAxisCount);
    QVERIFY(js != nullptr);
    js->settings()->calibrated()->setRawValue(false);
    const Joystick::AxisCalibration_t gasBefore = js->getAxisCalibration(WheelJoystick::kGasAxis);
    QSignalSpy activeSpy(js, &Joystick::axisCalibrationActiveChanged);

    // Cancelling halfway through, after only the gas pedal was pressed, keeps the previous calibration
    js->startAxisCalibration();
    js->_recordAxisCalibrationValues(wheelAxisValues(0, WheelJoystick::kPedalReleased, WheelJoystick::kPedalReleased));
    js->_recordAxisCalibrationValues(wheelAxisValues(0, WheelJoystick::kPedalFloored, WheelJoystick::kPedalReleased));
    js->cancelAxisCalibration();

    QVERIFY(!js->axisCalibrationActive());
    QCOMPARE(activeSpy.count(), 2);
    QVERIFY(!js->settings()->calibrated()->rawValue().toBool());
    QCOMPARE(js->getAxisCalibration(WheelJoystick::kGasAxis).center, gasBefore.center);
    QCOMPARE(js->getAxisCalibration(WheelJoystick::kGasAxis).reversed, gasBefore.reversed);

    // Cancelling when no calibration runs changes nothing
    js->cancelAxisCalibration();
    QCOMPARE(activeSpy.count(), 2);
}

void JoystickTest::_axisReversedTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Wheel Reverse Test"), WheelJoystick::kAxisCount);
    QVERIFY(js != nullptr);
    js->settings()->calibrated()->setRawValue(false);

    js->startAxisCalibration();
    js->_recordAxisCalibrationValues(wheelAxisValues(Joystick::AxisMin, WheelJoystick::kPedalFloored, WheelJoystick::kPedalFloored));
    js->_recordAxisCalibrationValues(wheelAxisValues(Joystick::AxisMax, WheelJoystick::kPedalReleased, WheelJoystick::kPedalReleased));
    js->_recordAxisCalibrationValues(wheelAxisValues(0, WheelJoystick::kPedalReleased, WheelJoystick::kPedalReleased));
    js->finishAxisCalibration();

    // Pedals resting at the top of their travel are reversed, so a floored pedal reads 100%
    const QList<int> brakeFloored = wheelAxisValues(0, WheelJoystick::kPedalReleased, WheelJoystick::kPedalFloored);
    QVERIFY(js->axisCalibrationInfo(WheelJoystick::kBrakeAxis).value("reversed").toBool());
    QCOMPARE(js->calibratedAxisValue(WheelJoystick::kBrakeAxis, brakeFloored), 1.0);

    // Turning steering right should read negative on this wheel, so its direction is reversed by hand
    QSignalSpy changedSpy(js, &Joystick::axisCalibrationChanged);
    const QList<int> halfRight = wheelAxisValues(16384, WheelJoystick::kPedalReleased, WheelJoystick::kPedalReleased);
    const double halfRightBefore = js->calibratedAxisValue(WheelJoystick::kSteeringAxis, halfRight);
    js->setAxisReversed(WheelJoystick::kSteeringAxis, true);
    QCOMPARE(changedSpy.count(), 1);
    QCOMPARE(js->calibratedAxisValue(WheelJoystick::kSteeringAxis, halfRight), -halfRightBefore);

    // Setting the same direction again does nothing
    js->setAxisReversed(WheelJoystick::kSteeringAxis, true);
    QCOMPARE(changedSpy.count(), 1);

    // The direction is saved with the calibration
    js->_loadFromSettingsIntoCalibrationData();
    QVERIFY(js->axisCalibrationInfo(WheelJoystick::kSteeringAxis).value("reversed").toBool());

    // Without a calibration the direction applies but is not saved
    js->settings()->calibrated()->setRawValue(false);
    js->setAxisReversed(WheelJoystick::kSteeringAxis, false);
    QVERIFY(!js->axisCalibrationInfo(WheelJoystick::kSteeringAxis).value("reversed").toBool());
}

void JoystickTest::_axisCalibrationInvalidArgumentsTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Wheel Invalid Arguments Test"), WheelJoystick::kAxisCount);
    QVERIFY(js != nullptr);
    const QList<int> values = wheelAxisValues(16384, WheelJoystick::kPedalReleased, WheelJoystick::kPedalReleased);
    QSignalSpy changedSpy(js, &Joystick::axisCalibrationChanged);

    // Axes beyond the device's axis count are ignored
    const QRegularExpression invalidAxis(QStringLiteral("Invalid axis index 8"));
    for (int i = 0; i < 4; i++) {
        expectLogMessage("Joystick.Joystick", QtWarningMsg, invalidAxis);
    }
    QVERIFY(js->axisCalibrationInfo(WheelJoystick::kAxisCount).isEmpty());
    QCOMPARE(js->calibratedAxisValue(WheelJoystick::kAxisCount, values), 0.0);
    js->setAxisTrim(WheelJoystick::kAxisCount, 0.1);
    js->setAxisReversed(WheelJoystick::kAxisCount, true);
    for (int i = 0; i < 4; i++) {
        verifyExpectedLogMessage();
    }

    // Trim ignores non-numbers and values it already has
    js->setAxisTrim(WheelJoystick::kSteeringAxis, std::nan(""));
    js->setAxisTrim(WheelJoystick::kSteeringAxis, 0.0);
    QCOMPARE(changedSpy.count(), 0);

    // Functions outside the axis function list are rejected
    expectLogMessage("Joystick.Joystick", QtWarningMsg, QRegularExpression(QStringLiteral("Invalid axis function")));
    QVERIFY(js->axisMixInputs(Joystick::maxAxisFunction).isEmpty());
    verifyExpectedLogMessage();
    expectLogMessage("Joystick.Joystick", QtWarningMsg, QRegularExpression(QStringLiteral("Invalid axis function")));
    js->setAxisMixInputs(-1, {WheelJoystick::mixInput(WheelJoystick::kGasAxis, 1.0)});
    verifyExpectedLogMessage();
    expectLogMessage("Joystick.Joystick", QtWarningMsg, QRegularExpression(QStringLiteral("Invalid axis function")));
    QCOMPARE(js->axisMixPreview(Joystick::maxAxisFunction, values), 0.0);
    verifyExpectedLogMessage();
}

void JoystickTest::_axisMixFunctionNamesTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Wheel Mix Names Test"), WheelJoystick::kAxisCount);
    QVERIFY(js != nullptr);

    // The Mixing tab lists the outputs in AxisFunction_t order
    const QStringList names = js->property("axisMixFunctionNames").toStringList();
    QCOMPARE(names.count(), static_cast<qsizetype>(Joystick::maxAxisFunction));
    QCOMPARE(names.at(Joystick::rollFunction), QStringLiteral("Roll"));
    QCOMPARE(names.at(Joystick::throttleFunction), QStringLiteral("Throttle"));
    QCOMPARE(names.at(Joystick::rollExtensionFunction), QStringLiteral("Roll Extension"));
    QCOMPARE(names.at(Joystick::additionalAxis6Function), QStringLiteral("Aux 6"));
}

void JoystickTest::_axisMixPreviewWithoutMixTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Wheel Preview Test"), WheelJoystick::kAxisCount);
    QVERIFY(js != nullptr);
    js->_setJoystickAxisForAxisFunction(Joystick::rollFunction, WheelJoystick::kSteeringAxis);

    // An output without a mix previews its assigned axis, and an output with neither previews zero
    const QList<int> halfRight = wheelAxisValues(16384, WheelJoystick::kPedalReleased, WheelJoystick::kPedalReleased);
    QVERIFY(qAbs(js->axisMixPreview(Joystick::rollFunction, halfRight) - 0.5) < 0.001);
    QCOMPARE(js->axisMixPreview(Joystick::yawFunction, halfRight), 0.0);
}

void JoystickTest::_axisMixInvalidStoredAxisTest()
{
    const QString name = QStringLiteral("Wheel Axis Count Change Test");

    // Throttle mixed from the gas pedal and an eighth axis, saved while the wheel reported 8 axes
    JoystickSDL* js = _createDiscovered(name, WheelJoystick::kAxisCount);
    QVERIFY(js != nullptr);
    js->setAxisMixInputs(Joystick::throttleFunction, {WheelJoystick::mixInput(WheelJoystick::kGasAxis, 1.0), WheelJoystick::mixInput(WheelJoystick::kAxisCount - 1, 0.5)});
    QCOMPARE(js->axisMixInputs(Joystick::throttleFunction).count(), 2);
    _discoveredJoysticks.clear();
    _mockJoystick.reset();
    SDLJoystick::pumpEvents();
    (void) JoystickSDL::discover();

    // The same wheel reconnected in a mode reporting 4 axes drops the input on the missing axis. The virtual
    // wheel and the joystick discovered for it are both Joysticks that load the saved mix, so it warns twice.
    const QRegularExpression missingAxis(QStringLiteral("Ignoring mix input with invalid axis 7"));
    expectLogMessage("Joystick.Joystick", QtWarningMsg, missingAxis);
    expectLogMessage("Joystick.Joystick", QtWarningMsg, missingAxis);
    js = _createDiscovered(name, 4);
    QVERIFY(js != nullptr);
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    const QVariantList inputs = js->axisMixInputs(Joystick::throttleFunction);
    QCOMPARE(inputs.count(), 1);
    QCOMPARE(inputs.at(0).toMap().value("axis").toInt(), WheelJoystick::kGasAxis);

    js->setAxisMixInputs(Joystick::throttleFunction, {});
}

void JoystickTest::_axisCalibrationFromPollingTest()
{
    JoystickSDL* js = _createDiscovered(QStringLiteral("Wheel Polling Calibration Test"), WheelJoystick::kAxisCount);
    QVERIFY(js != nullptr);
    QVERIFY(js->_open());
    js->settings()->calibrated()->setRawValue(false);
    js->_pollingFlags = Joystick::PollingForConfiguration;
    js->_axisElapsedTimer.start();
    QSignalSpy rawSpy(js, &Joystick::rawChannelValuesChanged);

    // Reports the axis positions through the polling loop, as the Axes tab sees them
    const auto poll = [this, js, &rawSpy](int steering, int gas, int brake) {
        if (!_mockJoystick->setAxis(WheelJoystick::kSteeringAxis, steering) || !_mockJoystick->setAxis(WheelJoystick::kGasAxis, gas) ||
            !_mockJoystick->setAxis(WheelJoystick::kBrakeAxis, brake) || !_mockJoystick->setAxis(WheelJoystick::kClutchAxis, WheelJoystick::kPedalReleased)) {
            return false;
        }
        SDLJoystick::pumpEvents();
        if (!js->_update()) {
            return false;
        }
        const qsizetype reports = rawSpy.count();
        return QTest::qWaitFor(
            [js, &rawSpy, reports]() {
                js->_handleAxis();
                return rawSpy.count() > reports;
            },
            TestTimeout::mediumMs());
    };

    // Full lock both ways with the pedals floored, then everything released
    js->startAxisCalibration();
    QVERIFY(poll(Joystick::AxisMin, WheelJoystick::kPedalFloored, WheelJoystick::kPedalFloored));
    QVERIFY(poll(Joystick::AxisMax, WheelJoystick::kPedalFloored, WheelJoystick::kPedalFloored));
    QVERIFY(poll(0, WheelJoystick::kPedalReleased, WheelJoystick::kPedalReleased));
    js->finishAxisCalibration();

    QVERIFY(js->settings()->calibrated()->rawValue().toBool());
    QCOMPARE(rawSpy.last().at(0).value<QVector<int>>().value(WheelJoystick::kGasAxis), WheelJoystick::kPedalReleased);
    QVERIFY(js->axisCalibrationInfo(WheelJoystick::kGasAxis).value("oneSided").toBool());
    QVERIFY(!js->axisCalibrationInfo(WheelJoystick::kSteeringAxis).value("oneSided").toBool());
    QCOMPARE(js->calibratedAxisValue(WheelJoystick::kGasAxis, wheelAxisValues(0, WheelJoystick::kPedalFloored, WheelJoystick::kPedalReleased)), 1.0);
    QCOMPARE(js->calibratedAxisValue(WheelJoystick::kSteeringAxis, wheelAxisValues(Joystick::AxisMax, 0, 0)), 1.0);

    js->_pollingFlags = Joystick::PollingNone;
    js->_close();
    js->settings()->calibrated()->setRawValue(false);
}

UT_REGISTER_TEST(JoystickTest)
