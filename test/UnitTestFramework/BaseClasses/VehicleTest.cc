#include "VehicleTest.h"

#include <QtCore/QStringList>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "Fact.h"
#include "Fixtures/VehicleTime.h"
#include "LinkManager.h"
#include "MAVLinkProtocol.h"
#include "MissionItem.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "ParameterManager.h"
#include "QGCCameraManager.h"
#include "QGCLoggingCategory.h"
#include "QGCMath.h"
#include "QmlObjectListModel.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

QGC_LOGGING_CATEGORY(VehicleTestLog, "Test.VehicleTest")

VehicleTest::VehicleTest(QObject* parent)
    : UnitTest(parent)
{}

void VehicleTest::init()
{
    if ((_autopilotType == MAV_AUTOPILOT_ARDUPILOTMEGA) && !apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    if ((_autopilotType == MAV_AUTOPILOT_BETAFLIGHT) && !betaflightFirmwareSupported()) {
        QSKIP("Betaflight support not registered in this build");
    }

    UnitTest::init();

    // Initialize vehicle management systems
    MultiVehicleManager::instance()->init();

    if (_shareVehicle) {
        _connectSharedMockLink();
    } else {
        _connectMockLink(_autopilotType, _failureMode);
    }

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
    // Controllers bound to a manual clock must not carry its paused deadlines into another test.
    const bool keep = !_manualClock && !QTest::currentTestFailed() && _sharedVehicleUsable();
    if (!keep) {
        _disconnectMockLink();
    }
    UnitTest::cleanup();
    // After UnitTest has put the settings back and checked the log
    if (keep && (QTest::currentTestFailed() || !_restoreSharedVehicle())) {
        _disconnectMockLink();
    }
}

void VehicleTest::cleanupTestCase()
{
    _disconnectMockLink();
    UnitTest::cleanupTestCase();
}

ManualScheduler& VehicleTest::useManualClock(ClockTarget target)
{
    if (!_manualClock) {
        _manualClock = new ManualScheduler(this);
    }
    const auto attach = [clock = _manualClock.data(), target](Vehicle* vehicle) {
        QVERIFY(vehicle);
        clock->setParent(vehicle);
        switch (target) {
        case ClockTarget::Parameters:
            vehicle->parameterManager()->setScheduler(clock);
            break;
        case ClockTarget::Commands:
            vehicle->_mavCmdQueue->setScheduler(*clock);
            break;
        case ClockTarget::CameraSteps:
            QVERIFY(vehicle->cameraManager());
            vehicle->cameraManager()->setStepScheduler(*clock);
            break;
        }
    };
    if (_vehicle) {
        attach(_vehicle);
    } else {
        connect(MultiVehicleManager::instance(), &MultiVehicleManager::vehicleAdded, _manualClock, attach, Qt::SingleShotConnection);
    }
    return *_manualClock;
}

void VehicleTest::_connectSharedMockLink()
{
    if (_sharedVehicleUsable()) {
        return;
    }
    _disconnectMockLink();
    QVERIFY_NO_FAILURE(_connectMockLink(_autopilotType, _failureMode));
    QVERIFY2(waitForParametersReady(), "Timeout waiting for parameters");
    // Home arrives with the first 1 Hz telemetry, so take it into what later functions get back
    QVERIFY2(
        waitForCondition([this] { return _vehicle && _vehicle->homePosition().isValid(); }, TestTimeout::mediumMs(), u"home position"), "Timeout waiting for the home position");

    _sharedLink = _mockLink;
    _sharedVehicle = _vehicle;
    _sharedLinkState = _mockLink->testState();
    _sharedHome = _vehicle->homePosition();
    _sharedFlightMode = _vehicle->flightMode();
    _sharedRebootRequired = _vehicle->rebootRequired();
    _sharedParameters.clear();
    const QList<Fact*> facts = _parameterFacts();
    for (Fact* const fact : facts) {
        _sharedParameters.insert(fact, fact->rawValue());
    }
}

QList<Fact*> VehicleTest::_parameterFacts() const
{
    QList<Fact*> facts;
    ParameterManager* const parameters = _vehicle->parameterManager();
    const QList<int> componentIds = parameters->componentIds();
    for (const int componentId : componentIds) {
        const QStringList names = parameters->parameterNames(componentId);
        for (const QString& name : names) {
            facts.append(parameters->getParameter(componentId, name));
        }
    }
    return facts;
}

bool VehicleTest::_sharedVehicleUsable() const
{
    return _sharedLink && (_sharedLink == _mockLink) && _mockLink->isConnected() && _sharedVehicle && (_sharedVehicle == _vehicle) &&
        (MultiVehicleManager::instance()->activeVehicle() == _vehicle) && (MultiVehicleManager::instance()->vehicles()->count() == 1) &&
        !_vehicle->vehicleLinkManager()->communicationLost();
}

bool VehicleTest::_restoreSharedVehicle()
{
    // Only a new connection forgets a parameter read since connecting, or that a reboot is required
    if ((_parameterFacts().size() != _sharedParameters.size()) || (_vehicle->rebootRequired() != _sharedRebootRequired)) {
        return false;
    }

    _mockLink->restoreTestState(_sharedLinkState);

    // Nothing of the last function is still under way, and the heartbeat shows the restored mode
    const auto settled = [this] {
        return _sharedVehicleUsable() && _vehicle->pendingMavCommands().isEmpty() && !_vehicle->parameterManager()->pendingWrites() && (_vehicle->armed() == _mockLink->armed()) &&
            (_vehicle->flightMode() == _sharedFlightMode);
    };
    if (!waitForCondition(settled, TestTimeout::mediumMs(), u"shared vehicle restored")) {
        return false;
    }

    // MockLink has the old values again, so the facts take them without writing to it
    for (auto parameter = _sharedParameters.cbegin(); parameter != _sharedParameters.cend(); ++parameter) {
        if (parameter.key()->rawValue() != parameter.value()) {
            parameter.key()->containerSetRawValue(parameter.value());
        }
    }
    _vehicle->_setHomePosition(_sharedHome);
    settleEventLoopForCleanup(1, 0);
    return _sharedVehicleUsable();
}

bool VehicleTest::waitForParametersReady(int timeoutMs)
{
    if (!_vehicle || !_vehicle->parameterManager()) {
        qCWarning(VehicleTestLog) << "waitForParametersReady: no vehicle or parameter manager";
        return false;
    }
    return waitForCondition(
        [this] { return _vehicle && _vehicle->parameterManager()->parametersReady(); }, (timeoutMs > 0) ? timeoutMs : TestTimeout::longMs(), QStringLiteral("parameters ready"));
}

bool VehicleTest::waitForInitialConnect(int timeoutMs)
{
    if (!_vehicle) {
        qCWarning(VehicleTestLog) << "waitForInitialConnect: no vehicle";
        return false;
    }
    return waitForCondition(
        [this] { return _vehicle && _vehicle->isInitialConnectComplete(); }, (timeoutMs > 0) ? timeoutMs : TestTimeout::longMs(), QStringLiteral("initial connect"));
}

void VehicleTest::simulateCommLoss(bool lost)
{
    if (!_mockLink) {
        return;
    }
    if (lost) {
        TestFixtures::silenceLink(*_mockLink);
    } else {
        _mockLink->setCommLost(false);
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
    const auto start = [&]() -> MockLink* {
        switch (autopilot) {
        case MAV_AUTOPILOT_PX4:
            return MockLink::startPX4MockLink(options, failureMode);
        case MAV_AUTOPILOT_ARDUPILOTMEGA:
            return MockLink::startAPMArduCopterMockLink(options, failureMode);
        case MAV_AUTOPILOT_BETAFLIGHT:
            return MockLink::startBetaflightMockLink(options, failureMode);
        case MAV_AUTOPILOT_GENERIC:
            return MockLink::startGenericMockLink(options, failureMode);
        case MAV_AUTOPILOT_INVALID:
            return MockLink::startNoInitialConnectMockLink(options);
        default:
            return nullptr;
        }
    };
    _connectMockLink(start, (autopilot == MAV_AUTOPILOT_INVALID) ? WaitFor::Vehicle : WaitFor::InitialConnect);
}

void VehicleTest::_connectMockLink(const std::function<MockLink*()>& start, WaitFor waitFor)
{
    if (_sharedLink && (_mockLink == _sharedLink)) {
        // The test asks for a link of its own
        QVERIFY_NO_FAILURE(_disconnectMockLink());
    }
    QVERIFY2(!_mockLink, "MockLink already connected");

    QSignalSpy spyVehicle(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged);

    _mockLink = start();
    QVERIFY2(_mockLink, "Failed to start MockLink");
    // Connect to destroyed signal to prevent dangling pointer
    (void) connect(_mockLink, &QObject::destroyed, this, [this]() { _mockLink = nullptr; });

    QVERIFY2(UnitTest::waitForSignal(spyVehicle, TestTimeout::longMs(), QStringLiteral("activeVehicleChanged")), "Timeout waiting for vehicle connection");
    _vehicle = MultiVehicleManager::instance()->activeVehicle();
    QVERIFY2(_vehicle != nullptr, "Vehicle should not be null after connection");
    // A test can close the vehicle itself (e.g. an accepted reboot), which destroys it without _disconnectMockLink
    (void) connect(_vehicle, &QObject::destroyed, this, [this, vehicle = _vehicle]() {
        if (_vehicle == vehicle) {
            _vehicle = nullptr;
        }
    });

    if (waitFor != WaitFor::Vehicle) {
        QVERIFY2(waitForInitialConnect(), "Timeout waiting for initial connect");
    }
    if (waitFor == WaitFor::Parameters) {
        QVERIFY2(waitForParametersReady(), "Timeout waiting for parameters");
    }
}

void VehicleTest::_disconnectMockLink()
{
    if (_manualClock && (_manualClock->parent() == this)) {
        // No vehicle arrived. Cancel the pending vehicleAdded connection.
        delete _manualClock;
    }
    _manualClock.clear();
    disconnectAdditionalVehicles();
    _sharedLink.clear();
    _sharedParameters.clear();
    MultiVehicleManager* const vehicleMgr = MultiVehicleManager::instance();
    if (_mockLink) {
        _mockLink->disconnect();
        _mockLink = nullptr;
    } else if (!vehicleMgr->activeVehicle()) {
        return;
    }
    // A test that closed the link itself can leave a vehicle that is still on its way out

    // QSignalSpy::wait returns immediately once the test has failed; poll so a failed test still removes its
    // vehicle before the next one starts.
    const bool vehicleRemoved = QTest::qWaitFor([vehicleMgr] { return !vehicleMgr->activeVehicle(); }, TestTimeout::longMs());
    _vehicle = vehicleMgr->activeVehicle();

    // Ensure old vehicle/MockLink cleanup fully settles before subsequent tests.
    UnitTest::settleEventLoopForCleanup();

    QVERIFY2(vehicleRemoved, "Timeout waiting for vehicle disconnection");
    QVERIFY2(!_vehicle, "Vehicle should be null after disconnection");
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

    return lines.join('\n');
}
