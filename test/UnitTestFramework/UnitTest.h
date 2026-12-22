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
class QQmlEngine;
class QRegularExpression;

// ============================================================================
// Test Selection
// ============================================================================

/// Selects every count-th test function of a test class, starting at the 1-based index, so one
/// class can be split across processes. A count of 0 selects all test functions.
struct TestShard
{
    uint index = 0;
    uint count = 0;
};

// ============================================================================
// Test Registration Macros
// ============================================================================

/// Register a test class. Its labels are the ones add_qgc_test() gives it in CMake.
#define UT_REGISTER_TEST(className) static UnitTestWrapper<className> s_##className##_registration(#className);

/// Register a standalone test (only runs when explicitly requested)
#define UT_REGISTER_TEST_STANDALONE(className) static UnitTestWrapper<className> s_##className##_registration(#className, UnitTestKind::Standalone);

/// Register a test that needs only QCoreApplication, without QML, vehicles or the settings toolbox.
/// Explicitly named suites use that harness when all opt in, unless --onscreen is requested.
#define UT_REGISTER_TEST_LIGHTWEIGHT(className) static UnitTestWrapper<className> s_##className##_registration(#className, UnitTestKind::Lightweight);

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

    // ========================================================================
    // Test Execution
    // ========================================================================

    /// Runs all registered unit tests matching the filter
    /// @param singleTest If non-empty, only run the test with this name
    /// @param outputFile Optional output file path for JUnit XML results
    /// @param labelFilter If set, only run tests with matching labels
    /// @param shard If set, only run this shard of each test's functions
    /// @return Number of test failures (0 = all passed)
    static int run(QStringView singleTest, const QString& outputFile = QString(), const QStringList& labelFilter = {}, TestShard shard = {});

    /// Returns the functions QTest would run for @a test, in declaration order, limited to @a shard when set
    static QStringList testFunctionNames(const QObject* test, TestShard shard = {});

    /// Returns the JUnit XML path for one test class: @a outputFile with the class name, and the shard
    /// index when sharded, inserted before ".xml" so classes and parallel shards never share a file
    static QString testOutputFileName(const QString& outputFile, const QString& testName, TestShard shard = {});

    /// Returns the three slowest of @a times that took a second or more with their times, slowest first
    static QString slowestFunctions(QList<FunctionTime> times);

    /// Sets the output file for JUnit XML test results
    static void setOutputFile(const QString& outputFile);

    /// Returns the names of the registered tests, limited to those with any of the labels when there are some
    static QStringList registeredTests(const QStringList& labelFilter = {});

    /// Returns total number of registered tests
    static int testCount();

    /// Registered lightweight tests, optionally filtered by label.
    static QStringList registeredLightweightTests(const QStringList& labelFilter = {});

    /// Registered tests that only run when named
    static QStringList standaloneTests();

    /// True if @a testName was registered as lightweight.
    static bool isLightweightTest(QStringView testName);

    /// Enable verbose output for debugging
    static void setVerbose(bool verbose);

    /// Check if verbose mode is enabled
    static bool isVerbose();

    /// The QML engine that a suite's functions share, made when first asked for and deleted once the suite is done:
    /// loading the application's QML modules anew for each function takes seconds in a Windows Debug build. It has those
    /// modules and the colored SVG images QGC controls use. A function sets context properties in a context of its own.
    static QQmlEngine* sharedQmlEngine();

    /// Find a vehicle setup component (e.g. "Frame", "Sensors", "Radio") by display name.
    /// Returns nullptr if not found.
    static VehicleComponent* findVehicleComponent(Vehicle* vehicle, const QString& name);

    // ========================================================================
    // Test Properties
    // ========================================================================

    bool standalone() const { return _standalone; }

    void setStandalone(bool standalone) { _standalone = standalone; }

    /// True if this test opted in to the lightweight (bare QCoreApplication) harness.
    /// Pure-logic tests set this via UT_REGISTER_TEST_LIGHTWEIGHT; it has no effect on
    /// the default full-QGCApplication run, where lightweight tests run like any other.
    bool lightweight() const { return _lightweight; }

    void setLightweight(bool lightweight) { _lightweight = lightweight; }

    /// Labels from CMake; empty for a suite that CTest does not run
    QStringList labels() const;

    /// True if this test has any of the labels, whose case doesn't matter
    bool hasAnyLabel(const QStringList& labels) const;

    /// Adds a unit test to the list. Should only be called by UnitTestWrapper.
    static void _addTest(UnitTest* test);

    // ========================================================================
    // File Comparison Utilities
    // ========================================================================

    /// Compares two files byte-by-byte
    /// @return true if files are identical, false otherwise
    static bool fileCompare(const QString& file1, const QString& file2);

protected slots:
    /// Called once before any test functions run (per test class)
    virtual void initTestCase();

    /// Called once after all test functions complete (per test class)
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

    /// Disconnect what connectAdditionalVehicle() connected, and wait for the vehicles to go
    void disconnectAdditionalVehicles();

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

    static QList<UnitTest*>& _testList();
    static QString& _outputFile();

    QHash<const Fact*, QVariant> _settingsBeforeTest;
    QList<QPointer<MockLink>> _additionalLinks;
    bool _unitTestRun = false;
    bool _initCalled = false;
    bool _cleanupCalled = false;
    bool _standalone = false;
    bool _lightweight = false;
};

// ============================================================================
// UnitTestWrapper - Handles static registration
// ============================================================================

enum class UnitTestKind
{
    Regular,
    Standalone,   ///< See UT_REGISTER_TEST_STANDALONE
    Lightweight,  ///< See UT_REGISTER_TEST_LIGHTWEIGHT
};

/// Template class for automatic test registration at static initialization time.
/// Test instances are owned by the wrapper via unique_ptr and destroyed at static
/// destruction time, avoiding leak-sanitizer reports.
template <class T>
class UnitTestWrapper
{
public:
    explicit UnitTestWrapper(const QString& name, UnitTestKind kind = UnitTestKind::Regular)
        : _unitTest(std::make_unique<T>())
    {
        _unitTest->setObjectName(name);
        _unitTest->setStandalone(kind == UnitTestKind::Standalone);
        _unitTest->setLightweight(kind == UnitTestKind::Lightweight);
        UnitTest::_addTest(_unitTest.get());
    }

private:
    std::unique_ptr<T> _unitTest;
};
