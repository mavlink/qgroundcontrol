#include "VehicleTest.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QRegularExpression>
#include <QtCore/QStringList>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "LinkManager.h"
#include "MAVLinkProtocol.h"
#include "MissionItem.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "ParameterManager.h"
#include "QGCLoggingCategory.h"
#include "QGCMath.h"
#include "Vehicle.h"

QGC_LOGGING_CATEGORY(VehicleTestLog, "Test.VehicleTest")

VehicleTest::VehicleTest(QObject* parent) : UnitTest(parent)
{
}

void VehicleTest::init()
{
    if ((_autopilotType == MAV_AUTOPILOT_ARDUPILOTMEGA) && !apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    if ((_autopilotType == MAV_AUTOPILOT_BETAFLIGHT) && !betaflightFirmwareSupported()) {
        QSKIP("Betaflight support not registered in this build");
    }

    UnitTest::init();

    if (_autopilotType == MAV_AUTOPILOT_BETAFLIGHT) {
        // Betaflight has no component metadata source; this connect-time warning is expected
        ignoreLogMessage("ComponentInformation.RequestMetaDataTypeStateMachine", QtWarningMsg,
                         QRegularExpression(QStringLiteral("failed to load metadata")));
    }

    // Initialize vehicle management systems
    MultiVehicleManager::instance()->init();

    _connectMockLink(_autopilotType, _failureMode);

    if (!_vehicle) {
        QFAIL("VehicleTest::init - Vehicle connection failed");
        return;
    }

    if (_waitForInitialConnect) {
        if (!waitForInitialConnect()) {
            QFAIL("VehicleTest::init - Timeout waiting for initial connect");
            return;
        }
    }

    if (_waitForParameters) {
        if (!waitForParametersReady()) {
            QFAIL("VehicleTest::init - Timeout waiting for parameters");
            return;
        }
    }
}

void VehicleTest::cleanup()
{
    dumpFailureContextIfTestFailed(QStringLiteral("before VehicleTest teardown"));
    _disconnectMockLink();
    UnitTest::cleanup();
}

bool VehicleTest::waitForParametersReady(int timeoutMs)
{
    if (!_vehicle || !_vehicle->parameterManager()) {
        qCWarning(VehicleTestLog) << "waitForParametersReady: no vehicle or parameter manager";
        return false;
    }

    if (timeoutMs <= 0) {
        timeoutMs = TestTimeout::longMs();
    }

    if (_vehicle->parameterManager()->parametersReady()) {
        return true;
    }

    QSignalSpy spy(_vehicle->parameterManager(), &ParameterManager::parametersReadyChanged);
    if (!spy.isValid()) {
        qCWarning(VehicleTestLog) << "waitForParametersReady: Failed to create signal spy";
        return false;
    }

    if (_vehicle->parameterManager()->parametersReady()) {
        return true;
    }

    return UnitTest::waitForSignal(spy, timeoutMs, QStringLiteral("ParameterManager::parametersReadyChanged"));
}

bool VehicleTest::waitForInitialConnect(int timeoutMs)
{
    if (!_vehicle) {
        qCWarning(VehicleTestLog) << "waitForInitialConnect: no vehicle";
        return false;
    }

    if (timeoutMs <= 0) {
        timeoutMs = TestTimeout::longMs();
    }

    if (_vehicle->isInitialConnectComplete()) {
        return true;
    }

    QSignalSpy spy(_vehicle, &Vehicle::initialConnectComplete);
    if (!spy.isValid()) {
        qCWarning(VehicleTestLog) << "waitForInitialConnect: Failed to create signal spy";
        return false;
    }

    if (_vehicle->isInitialConnectComplete()) {
        return true;
    }

    return UnitTest::waitForSignal(spy, timeoutMs, QStringLiteral("Vehicle::initialConnectComplete"));
}

void VehicleTest::simulateCommLoss(bool lost)
{
    if (!_mockLink) {
        return;
    }
    _mockLink->setCommLost(lost);
    if (lost) {
        // Deliver what the worker sent before the flag took effect, so no heartbeat arrives after this returns
        _mockLink->waitForWorkerIdle();
        QCoreApplication::sendPostedEvents();
    }
}

void VehicleTest::simulateConnectionRemoved()
{
    if (_mockLink) {
        _mockLink->simulateConnectionRemoved();
    }
}

void VehicleTest::_connectMockLink(MAV_AUTOPILOT autopilot, MockConfiguration::FailureMode_t failureMode, MockConfiguration::Options options)
{
    QVERIFY2(!_mockLink, "MockLink already connected");

    QSignalSpy spyVehicle(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged);
    QVERIFY2(spyVehicle.isValid(), "Failed to create spy for activeVehicleChanged");

    switch (autopilot) {
        case MAV_AUTOPILOT_PX4:
            _mockLink = MockLink::startPX4MockLink(options, failureMode);
            break;
        case MAV_AUTOPILOT_ARDUPILOTMEGA:
            _mockLink = MockLink::startAPMArduCopterMockLink(options, failureMode);
            break;
        case MAV_AUTOPILOT_BETAFLIGHT:
            _mockLink = MockLink::startBetaflightMockLink(options, failureMode);
            break;
        case MAV_AUTOPILOT_GENERIC:
            _mockLink = MockLink::startGenericMockLink(options, failureMode);
            break;
        case MAV_AUTOPILOT_INVALID:
            _mockLink = MockLink::startNoInitialConnectMockLink(options);
            break;
        default:
            QFAIL(qPrintable(QStringLiteral("Unsupported autopilot type: %1").arg(autopilot)));
            return;
    }

    // Connect to destroyed signal to prevent dangling pointer
    if (_mockLink) {
        (void)connect(_mockLink, &QObject::destroyed, this, [this]() { _mockLink = nullptr; });
    }

    QVERIFY2(UnitTest::waitForSignal(spyVehicle, TestTimeout::longMs(), QStringLiteral("activeVehicleChanged")),
             "Timeout waiting for vehicle connection");
    _vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY2(_vehicle != nullptr, "Vehicle should not be null after connection");
    // A test can close the vehicle itself (e.g. an accepted reboot), which destroys it without _disconnectMockLink
    (void) connect(_vehicle, &QObject::destroyed, this, [this, vehicle = _vehicle]() {
        if (_vehicle == vehicle) {
            _vehicle = nullptr;
        }
    });

    if (autopilot != MAV_AUTOPILOT_INVALID) {
        QVERIFY2(waitForInitialConnect(), "Timeout waiting for initial connect");
    }
}

void VehicleTest::_disconnectMockLink()
{
    if (_mockLink) {
        _mockLink->disconnect();
        _mockLink = nullptr;

        // QSignalSpy::wait returns immediately once the test has failed; poll so a failed test still removes its
        // vehicle before the next one starts.
        MultiVehicleManager* const vehicleMgr = MultiVehicleManager::instance();
        const bool vehicleRemoved =
            QTest::qWaitFor([vehicleMgr] { return !vehicleMgr->activeVehicle(); }, TestTimeout::longMs());
        _vehicle = vehicleMgr->activeVehicle();

        // Ensure old vehicle/MockLink cleanup fully settles before subsequent tests.
        UnitTest::settleEventLoopForCleanup();

        QVERIFY2(vehicleRemoved, "Timeout waiting for vehicle disconnection");
        QVERIFY2(!_vehicle, "Vehicle should be null after disconnection");
    }
}

void VehicleTest::_linkDeleted(const LinkInterface* link)
{
    if (link == _mockLink) {
        _mockLink = nullptr;
    }
}

QString VehicleTest::failureContextSummary() const
{
    QStringList lines;

    const QString baseSummary = UnitTest::failureContextSummary();
    if (!baseSummary.isEmpty()) {
        lines.append(baseSummary.split('\n', Qt::SkipEmptyParts));
    }

    lines.append(QStringLiteral("VehicleTest: vehicle=%1 mockLink=%2")
                     .arg(_vehicle ? QStringLiteral("present") : QStringLiteral("null"))
                     .arg(_mockLink ? QStringLiteral("present") : QStringLiteral("null")));

    if (_vehicle) {
        lines.append(QStringLiteral("VehicleTest: vehicle.id=%1 initialConnectComplete=%2")
                         .arg(_vehicle->id())
                         .arg(_vehicle->isInitialConnectComplete()));
        if (_vehicle->parameterManager()) {
            lines.append(QStringLiteral("VehicleTest: parametersReady=%1")
                             .arg(_vehicle->parameterManager()->parametersReady()));
        }
    }

    if (_mockLink) {
        lines.append(QStringLiteral("VehicleTest: mockLink.connected=%1").arg(_mockLink->isConnected()));
    }

    return lines.join('\n');
}
