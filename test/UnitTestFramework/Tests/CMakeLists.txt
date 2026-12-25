target_sources(
    QGCUnitTests
    PRIVATE
        AllocationTrackerTest.cc
        SignalEmitter.h
)

# File-scope `using namespace TestFixtures;` would leak into later sources of a unity unit.
set_source_files_properties(
    TestFixturesTest.cc
    TARGET_DIRECTORY
    QGCUnitTests
    PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(LocalHttpTestServerTest LABELS Unit)
add_qgc_test(AllocationTrackerTest LABELS Unit)
add_qgc_test_suites(
    MultiSignalSpyTest
    TestBaseClassesTest
    TestFixturesTest
    UnitTestLogExpectationTest
    LABELS Unit
)
add_qgc_test_suites(UnitTestAsyncHelpersTest LABELS Unit Utilities)
