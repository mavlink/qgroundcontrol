#pragma once

#include <functional>
#include <memory>
#include <utility>

#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QStringList>
#include <QtCore/QStringView>
#include <QtCore/QVariant>
#include <QtTest/QTest>

#include "UnitTestBase.h"

class MockLink;
class MockVehicleFixture;
class QQmlEngine;
class QRegularExpression;

// ============================================================================
// Test Registration Macros
// ============================================================================

enum class UnitTestKind
{
    Regular,
    Standalone,
    Lightweight,
};

#define UT_REGISTER_TEST_KIND(className, kind) \
    [[maybe_unused]] static const bool s_##className##_registration = UnitTest::registerTest<className>(QStringLiteral(#className), UnitTestKind::kind);

/// Register a test class. Its labels are the ones add_qgc_test() gives it in CMake.
#define UT_REGISTER_TEST(className) UT_REGISTER_TEST_KIND(className, Regular)

/// Register a standalone test (only runs when explicitly requested)
#define UT_REGISTER_TEST_STANDALONE(className) UT_REGISTER_TEST_KIND(className, Standalone)

/// Register a test that needs only QCoreApplication, without QML, vehicles or the settings toolbox.
/// Explicitly named suites use that harness when all opt in, unless --onscreen is requested.
#define UT_REGISTER_TEST_LIGHTWEIGHT(className) UT_REGISTER_TEST_KIND(className, Lightweight)

// ============================================================================
// Test Assertion Macros
// ============================================================================

// Coordinate helpers live in UnitTestCoords.h, the wait macros in UnitTestBase.h.

#include "UnitTestMath.h"

// ============================================================================
// Forward Declarations
// ============================================================================

class Fact;
class MissionItem;
class Vehicle;
class VehicleComponent;

// ============================================================================

// UnitTest Base Class
// ============================================================================

/// Base class for all QGC unit tests
/// Provides common test infrastructure including file comparison utilities,
/// temporary file management, and test lifecycle management.
/// For tests requiring a vehicle connection, use VehicleTest instead.
class UnitTest : public UnitTestBase
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(UnitTest)

public:
    explicit UnitTest(QObject* parent = nullptr);
    ~UnitTest() override;

    /// The QML engine that a suite's functions share, made when first asked for and deleted once the suite is done:
    /// loading the application's QML modules anew for each function takes seconds in a Windows Debug build. It has those
    /// modules and the colored SVG images QGC controls use. A function sets context properties in a context of its own.
    static QQmlEngine* sharedQmlEngine();

    /// For the test runner, once a suite is done
    static void deleteSharedQmlEngine();

    /// Find a vehicle setup component (e.g. "Frame", "Sensors", "Radio") by display name.
    /// Returns nullptr if not found.
    static VehicleComponent* findVehicleComponent(Vehicle* vehicle, const QString& name);

    // ========================================================================
    // Test Properties
    // ========================================================================

    /// Fixtures can own Qt services that require an application. Register only a factory before main().
    template <class T>
    static bool registerTest(const QString& name, UnitTestKind kind)
    {
        return _registerTest(name, kind, []() -> std::unique_ptr<UnitTest> { return std::make_unique<T>(); });
    }

    // ========================================================================
    // File Comparison Utilities
    // ========================================================================

    /// Compares two files byte-by-byte
    /// @return true if files are identical, false otherwise
    static bool fileCompare(const QString& file1, const QString& file2);

protected slots:
    /// Called once before any test functions run (per test class)
    virtual void initTestCase();

    /// Called once after all test functions complete (per test class). Fails on the warnings that initTestCase(),
    /// cleanupTestCase() and the code between test functions logged, but for those the last test function ignored:
    /// overrides call it last.
    virtual void cleanupTestCase();

    /// Called before each test function
    void init() override;

    /// Called after each test function: gives every app setting the value it had before the test, and fails a test that
    /// leaves a vehicle or link behind
    void cleanup() override;

protected:
    /// True when an ArduPilot firmware plugin factory is registered. Single-firmware
    /// builds (e.g. custom) don't register one; APM-specific tests should QSKIP.
    static bool apmFirmwareSupported();

    /// True when a Betaflight firmware plugin factory is registered.
    static bool betaflightFirmwareSupported();

    /// Adds the state of the application to failure dumps.
    QString failureContextSummary() const override;

    /// Declare that a showAppMessage() call matching @a messagePattern is required.
    /// Call verifyExpectedLogMessage() after the code that should emit it.
    /// Convenience wrapper over expectLogMessage for the QGCAppMessageLog category.
    void expectAppMessage(const QRegularExpression& messagePattern);

    /// Write a vehicle parameter and wait until the vehicle has acknowledged it, so no write is in flight when the test
    /// ends. If the parameter needs a vehicle reboot, the reboot notice is required too. Does nothing if the value is
    /// already set, as that sends nothing. Fails the test on a timeout: call it in QVERIFY_NO_FAILURE().
    void setVehicleParameter(Fact* fact, const QVariant& rawValue);

    /// Connect a vehicle beside the one a test already has, which stays the active one, and wait until it is ready.
    /// @a start calls one of the MockLink::start...() functions. The link is disconnected before the test's own link,
    /// or else by cleanup(), so a test only does it as part of what it checks.
    /// @return Null after failing the test
    std::pair<Vehicle*, MockLink*> connectAdditionalVehicle(const std::function<MockLink*()>& start);

    /// The vehicles that the test connected. cleanup() only disconnects the additional ones.
    MockVehicleFixture& mockVehicles() { return *_mockVehicles; }

    void startLogCapture() override;
    void stopLogCapture() override;
    QList<TestLogMessage> capturedLogMessages() const override;

    /// Describes the vehicles and links that still exist, but for @a kept and its vehicle; empty when there are none
    static QString leftovers(const MockLink* kept = nullptr);

    /// The link a fixture keeps connected from one test function to the next
    virtual const MockLink* keptMockLink() const { return nullptr; }

private:
    static QStringList _vehicleContext(Vehicle* vehicle, const Vehicle* activeVehicle);
    void _resetTestState();
    void _saveSettings();
    void _restoreSettings();
    void _failOnLeftovers();

    /// Defined in UnitTestRunner.cc, which owns the list
    static bool _registerTest(const QString& name, UnitTestKind kind, std::unique_ptr<UnitTest> (*create)());

    QHash<const Fact*, QVariant> _settingsBeforeTest;
    const std::unique_ptr<MockVehicleFixture> _mockVehicles;
    bool _unitTestRun = false;
    bool _initCalled = false;
    bool _cleanupCalled = false;
};
