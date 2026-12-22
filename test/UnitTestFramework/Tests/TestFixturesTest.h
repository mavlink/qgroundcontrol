#pragma once

#include "UnitTest.h"

/// Unit tests for TestFixtures to ensure the test infrastructure itself is reliable
class TestFixturesTest : public UnitTest
{
    Q_OBJECT

public:
    TestFixturesTest() = default;

private slots:
    // Coordinate Fixtures
    void _testCoordinateComparisons_data();
    void _testCoordinateComparisons();
    void _testCoordWaypointPath();

    // TempFile/TempDir Fixtures
    void _testTempFileFixture();
    void _testTempFileFixtureWithTemplate();
    void _testTempJsonFileFixture();
    void _testTempDirFixture();
    void _testTempDirFixtureCreateFile();
    void _testNetworkReplyFixture();
    void _testSingleInstanceLockFixture();

    void _testWaitForSignalCountHelper();

    // UnitTest isolation
    void _testSettingsRestored_data();
    void _testSettingsRestored();
    void _testLeftoversNameVehiclesAndLinks();

    // LoggingCategoryFixture
    void _testLoggingCategoryFixtureRestore();
};
