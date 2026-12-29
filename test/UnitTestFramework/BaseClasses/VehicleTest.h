#pragma once

#include <functional>

#include <QtCore/QHash>
#include <QtCore/QPointer>
#include <QtCore/QVariant>
#include <QtPositioning/QGeoCoordinate>

#include "MAVLinkMessageType.h"
#include "MockConfiguration.h"
#include "MockLink.h"
#include "UnitTest.h"

class Fact;
class Vehicle;
class LinkInterface;
class ManualScheduler;
class MissionItem;

// ============================================================================
// Parameterized Test Data Providers (Vehicle-related)
// ============================================================================

namespace TestData {

/// Adds autopilot type rows for data-driven tests
/// Creates rows: "PX4" and "ArduPilot" with corresponding MAV_AUTOPILOT values
/// Usage in _data() method: TestData::addAutopilotRows();
inline void addAutopilotRows()
{
    QTest::addColumn<MAV_AUTOPILOT>("autopilot");
    QTest::addColumn<QString>("autopilotName");

    QTest::newRow("PX4") << MAV_AUTOPILOT_PX4 << QStringLiteral("PX4");
    QTest::newRow("ArduPilot") << MAV_AUTOPILOT_ARDUPILOTMEGA << QStringLiteral("ArduPilot");
}

}  // namespace TestData

/// Fetch autopilot data in parameterized test
/// Must be used in test function after UT_PARAMETERIZED_TEST with TestData::addAutopilotRows()
#define UT_FETCH_AUTOPILOT()          \
    QFETCH(MAV_AUTOPILOT, autopilot); \
    QFETCH(QString, autopilotName)

// ============================================================================
// VehicleTest Base Class
// ============================================================================

/// @file
/// @brief Base class for tests requiring a connected vehicle

/// Test fixture that automatically connects a MockLink vehicle before each test
/// and disconnects after. Use this when your tests need an active vehicle.
///
/// Example usage:
/// @code
/// class MyVehicleTest : public VehicleTest
/// {
///     Q_OBJECT
/// private slots:
///     void _testSomething() {
///         // vehicle() is already connected and ready
///         QVERIFY(vehicle());
///         QCOMPARE(vehicle()->armed(), false);
///     }
/// };
/// @endcode
class VehicleTest : public UnitTest
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(VehicleTest)

public:
    explicit VehicleTest(QObject* parent = nullptr);
    ~VehicleTest() override = default;

    /// Returns the connected vehicle (only valid during test execution)
    Vehicle* vehicle() const { return _vehicle; }

    /// Returns the MockLink (only valid during test execution)
    MockLink* mockLink() const { return _mockLink; }

    /// Returns the autopilot type used for this test
    MAV_AUTOPILOT autopilotType() const { return _autopilotType; }

protected slots:
    void init() override;
    void cleanup() override;
    void cleanupTestCase() override;

protected:
    enum class ClockTarget
    {
        Parameters,
        Commands,
        CameraSteps,
    };

    /// Share one clock among the selected controllers of this vehicle. Before connecting, this applies to the
    /// next vehicle from creation, since parameter loading can start before the vehicle becomes active.
    ManualScheduler& useManualClock(ClockTarget target);

    /// Call from the constructor to keep one connected vehicle for the suite's functions, instead of connecting one for
    /// each. After a function, the parameters, the home position, the flight mode and what MockLink simulates or recorded
    /// are put back. A new vehicle is connected when the function failed, or ended or replaced the connection. Not for
    /// suites which test connecting, disconnecting or other state of one connection, such as a downloaded plan, or which
    /// change what MockLink::restoreTestState() leaves alone, such as the simulated FTP server.
    void setShareVehicle() { _shareVehicle = true; }

    /// Connects the shared vehicle of setShareVehicle(), unless it still is connected. init() does this, so only a
    /// VehicleTestManualConnect suite calls it.
    void _connectSharedMockLink();

    const MockLink* keptMockLink() const override { return _sharedLink; }

    /// Waits for vehicle parameters to be fully loaded
    bool waitForParametersReady(int timeoutMs = 0);

    /// Waits for initial connect sequence to complete
    bool waitForInitialConnect(int timeoutMs = 0);

    /// Set the autopilot type before init() is called
    void setAutopilotType(MAV_AUTOPILOT type) { _autopilotType = type; }

    /// Set failure mode for MockLink
    void setFailureMode(MockConfiguration::FailureMode_t mode) { _failureMode = mode; }

    /// Set whether to wait for parameters during init()
    void setWaitForParameters(bool wait) { _waitForParameters = wait; }

    /// Set whether to wait for initial connect during init()
    void setWaitForInitialConnect(bool wait) { _waitForInitialConnect = wait; }

    /// Simulate communication loss
    void simulateCommLoss(bool lost);

    /// Simulate connection removed
    void simulateConnectionRemoved();

    // ========================================================================
    // MockLink Vehicle Helpers (for tests that need custom connection logic)
    // ========================================================================

    /// Connects a MockLink vehicle and waits for initial connect sequence
    /// @param autopilot Autopilot type (PX4, ArduPilot, Generic)
    /// @param failureMode Optional failure mode for testing error handling
    /// @param options Optional MockConfiguration options
    void _connectMockLink(MAV_AUTOPILOT autopilot = MAV_AUTOPILOT_PX4, MockConfiguration::FailureMode_t failureMode = MockConfiguration::FailNone,
                          MockConfiguration::Options options = MockConfiguration::OptionNone);

    /// What _connectMockLink() waits for
    enum class WaitFor
    {
        Vehicle,
        InitialConnect,
        Parameters,  ///< The initial connect and the parameters
    };

    /// Connects the MockLink that @a start returns: one of the MockLink::start...() functions, or startMockLink() with a
    /// configuration of its own. @a start can also prepare the link, whose vehicle sends nothing until it returns to
    /// the event loop.
    void _connectMockLink(const std::function<MockLink*()>& start, WaitFor waitFor = WaitFor::InitialConnect);

    /// Connects MockLink without waiting for initial connect sequence
    void _connectMockLinkNoInitialConnectSequence(MockConfiguration::Options options = MockConfiguration::OptionNone)
    {
        _connectMockLink(MAV_AUTOPILOT_INVALID, MockConfiguration::FailNone, options);
    }

    /// Disconnects the current MockLink and waits for vehicle to be removed
    void _disconnectMockLink();

    QString failureContextSummary() const override;

    MockLink* _mockLink = nullptr;
    Vehicle* _vehicle = nullptr;

private slots:
    void _linkDeleted(const LinkInterface* link);

private:
    QPointer<ManualScheduler> _manualClock;

    bool _sharedVehicleUsable() const;
    /// Waits for the shared vehicle to be as it was after connecting
    bool _restoreSharedVehicle();
    QList<Fact*> _parameterFacts() const;

    bool _shareVehicle = false;
    QPointer<MockLink> _sharedLink;
    QPointer<Vehicle> _sharedVehicle;
    MockLink::TestState _sharedLinkState;
    QHash<Fact*, QVariant> _sharedParameters;
    QGeoCoordinate _sharedHome;
    QString _sharedFlightMode;
    bool _sharedRebootRequired = false;

    MAV_AUTOPILOT _autopilotType = MAV_AUTOPILOT_PX4;
    MockConfiguration::FailureMode_t _failureMode = MockConfiguration::FailNone;
    bool _waitForParameters = false;
    bool _waitForInitialConnect = true;
};

/// Convenience class for ArduPilot-specific vehicle tests
class VehicleTestAPM : public VehicleTest
{
    Q_OBJECT

public:
    explicit VehicleTestAPM(QObject* parent = nullptr)
        : VehicleTest(parent)
    {
        setAutopilotType(MAV_AUTOPILOT_ARDUPILOTMEGA);
    }
};

/// Convenience class for Betaflight-specific vehicle tests
class VehicleTestBetaflight : public VehicleTest
{
    Q_OBJECT

public:
    explicit VehicleTestBetaflight(QObject* parent = nullptr)
        : VehicleTest(parent)
    {
        setAutopilotType(MAV_AUTOPILOT_BETAFLIGHT);
    }
};

/// Test fixture that connects MockLink but skips the initial connect sequence.
class VehicleTestNoInitialConnect : public VehicleTest
{
    Q_OBJECT

public:
    explicit VehicleTestNoInitialConnect(QObject* parent = nullptr)
        : VehicleTest(parent)
    {
        setWaitForInitialConnect(false);
    }
};
