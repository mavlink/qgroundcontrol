#include "VehicleTest.h"

#include <QtCore/QStringList>
#include <QtCore/QVariant>
#include <QtPositioning/QGeoCoordinate>
#include <QtTest/QTest>

#include "Fact.h"
#include "Fixtures/VehicleTime.h"
#include "GeoFenceManager.h"
#include "GimbalController.h"
#include "MAVLinkMessageInfo.h"
#include "MissionItem.h"
#include "MissionManager.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "ParameterManager.h"
#include "QGCCameraManager.h"
#include "QGCMath.h"
#include "QmlObjectListModel.h"
#include "RallyPointManager.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

namespace {

MockLink* startMockLink(MAV_AUTOPILOT autopilot, MockConfiguration::FailureMode_t failureMode = MockConfiguration::FailNone,
                        MockConfiguration::Options options = MockConfiguration::OptionNone)
{
    switch (autopilot) {
    case MAV_AUTOPILOT_PX4:
        return MockLink::startPX4MockLink(options, failureMode);
    case MAV_AUTOPILOT_ARDUPILOTMEGA:
        return MockLink::startAPMArduCopterMockLink(options, failureMode);
    case MAV_AUTOPILOT_BETAFLIGHT:
        return MockLink::startBetaflightMockLink(options, failureMode);
    case MAV_AUTOPILOT_GENERIC:
        return MockLink::startGenericMockLink(options, failureMode);
    default:
        return nullptr;
    }
}

}  // namespace

/// The vehicle of setShareVehicle(), and its state after connecting
struct VehicleTest::SharedVehicle
{
    QPointer<MockLink> link;
    QPointer<Vehicle> vehicle;
    MockLink::TestState linkState;
    ParameterSnapshot parameters;
    QGeoCoordinate home;
    QString flightMode;
    bool rebootRequired = false;
};

VehicleTest::VehicleTest(QObject* parent)
    : UnitTest(parent)
{}

VehicleTest::~VehicleTest() = default;

const MockLink* VehicleTest::keptMockLink() const
{
    return _shared ? _shared->link.data() : nullptr;
}

void VehicleTest::init()
{
    if ((_autopilotType == MAV_AUTOPILOT_ARDUPILOTMEGA) && !apmFirmwareSupported()) {
        QSKIP("ArduPilot support not registered in this build");
    }
    if ((_autopilotType == MAV_AUTOPILOT_BETAFLIGHT) && !betaflightFirmwareSupported()) {
        QSKIP("Betaflight support not registered in this build");
    }

    _recentMessages.clear();
    UnitTest::init();

    // Initialize vehicle management systems
    MultiVehicleManager::instance()->init();

    if (_shareVehicle) {
        _connectSharedMockLink();
    } else if (_skipInitialConnect) {
        _connectMockLinkNoInitialConnectSequence();
    } else {
        _connectMockLink([this] { return startMockLink(_autopilotType); }, _waitFor);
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
        case ClockTarget::Plans:
            QVERIFY(vehicle->missionManager());
            QVERIFY(vehicle->geoFenceManager());
            QVERIFY(vehicle->rallyPointManager());
            vehicle->missionManager()->setScheduler(*clock);
            vehicle->geoFenceManager()->setScheduler(*clock);
            vehicle->rallyPointManager()->setScheduler(*clock);
            break;
        case ClockTarget::Gimbal:
            QVERIFY(vehicle->gimbalController());
            vehicle->gimbalController()->setScheduler(*clock);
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
    QVERIFY_NO_FAILURE(_connectMockLink([this] { return startMockLink(_autopilotType); }, WaitFor::Parameters));
    // Home arrives with the first 1 Hz telemetry, so take it into what later functions get back
    QVERIFY2(
        waitForCondition([this] { return _vehicle && _vehicle->homePosition().isValid(); }, TestTimeout::mediumMs(), u"home position"), "Timeout waiting for the home position");

    _shared = std::make_unique<SharedVehicle>(SharedVehicle{
        .link = _mockLink,
        .vehicle = _vehicle,
        .linkState = _mockLink->testState(),
        .parameters = ParameterSnapshot(_parameterFacts()),
        .home = _vehicle->homePosition(),
        .flightMode = _vehicle->flightMode(),
        .rebootRequired = _vehicle->rebootRequired(),
    });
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
    return _shared && _shared->link && (_shared->link == _mockLink) && _mockLink->isConnected() && _shared->vehicle && (_shared->vehicle == _vehicle) &&
        (MultiVehicleManager::instance()->activeVehicle() == _vehicle) && (MultiVehicleManager::instance()->vehicles()->count() == 1) &&
        !_vehicle->vehicleLinkManager()->communicationLost();
}

bool VehicleTest::_restoreSharedVehicle()
{
    if (_vehicle->rebootRequired() != _shared->rebootRequired) {
        return false;
    }

    _mockLink->restoreTestState(_shared->linkState);

    // Nothing of the last function is still under way, and the heartbeat shows the restored mode
    const auto settled = [this] {
        return _sharedVehicleUsable() && _vehicle->pendingMavCommands().isEmpty() && !_vehicle->parameterManager()->pendingWrites() && (_vehicle->armed() == _mockLink->armed()) &&
            (_vehicle->flightMode() == _shared->flightMode);
    };
    if (!waitForCondition(settled, TestTimeout::mediumMs(), u"shared vehicle restored")) {
        return false;
    }

    // MockLink has the old values again, so the facts take them without writing to it
    if (!_shared->parameters.restore(_parameterFacts()) || !_sharedVehicleUsable()) {
        return false;
    }
    _vehicle->_setHomePosition(_shared->home);
    settleEventLoopForCleanup(1, 0);
    return _sharedVehicleUsable();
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
    _connectMockLink([&] { return startMockLink(autopilot, failureMode, options); });
}

void VehicleTest::_connectMockLinkNoInitialConnectSequence(MockConfiguration::Options options)
{
    _connectMockLink([options] { return MockLink::startNoInitialConnectMockLink(options); }, WaitFor::Vehicle);
}

void VehicleTest::_connectMockLink(const MockVehicleFixture::Start& start, WaitFor waitFor)
{
    if (_shared && _shared->link && (_mockLink == _shared->link)) {
        // The test asks for a link of its own
        QVERIFY_NO_FAILURE(_disconnectMockLink());
    }

    const bool connected = mockVehicles().connect(start, WaitFor::Vehicle);
    _mockLink = mockVehicles().link();
    _vehicle = mockVehicles().vehicle();
    // A test can close either itself (e.g. an accepted reboot), which destroys them without _disconnectMockLink
    if (_mockLink) {
        (void) connect(_mockLink, &QObject::destroyed, this, [this, link = _mockLink]() {
            if (_mockLink == link) {
                _mockLink = nullptr;
            }
        });
    }
    if (_vehicle) {
        (void) connect(_vehicle, &Vehicle::mavlinkMessageReceived, this, [this](const mavlink_message_t& message) {
            constexpr qsizetype kHistoryLimit = 16;
            if (_recentMessages.size() == kHistoryLimit) {
                _recentMessages.removeFirst();
            }
            _recentMessages.append(message.msgid);
        });
        (void) connect(_vehicle, &QObject::destroyed, this, [this, vehicle = _vehicle]() {
            if (_vehicle == vehicle) {
                _vehicle = nullptr;
            }
        });
    }
    if (connected) {
        (void) mockVehicles().wait(waitFor);
    }
}

void VehicleTest::_disconnectMockLink()
{
    if (_manualClock && (_manualClock->parent() == this)) {
        // No vehicle arrived. Cancel the pending vehicleAdded connection.
        delete _manualClock;
    }
    _manualClock.clear();
    _shared.reset();
    mockVehicles().disconnect();
    _mockLink = nullptr;
    _vehicle = nullptr;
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

    if (_manualClock) {
        lines.append(QStringLiteral("Manual clock: %1 us, %2 pending deadlines").arg(_manualClock->nowUs()).arg(_manualClock->pendingCount()));
    }
    if (!_recentMessages.isEmpty()) {
        QStringList names;
        for (const quint32 id : _recentMessages) {
            const auto* const info = MAVLinkMessageInfo::byId(static_cast<int>(id));
            names.append(info ? QString::fromLatin1(info->name) : QString::number(id));
        }
        lines.append(QStringLiteral("Recent MockLink messages: %1").arg(names.join(QStringLiteral(", "))));
    }
    return lines.join('\n');
}
