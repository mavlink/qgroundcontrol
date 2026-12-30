target_sources(
    QGCUnitTests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/AllocationTracker.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/AllocationTracker.h
        ${CMAKE_CURRENT_SOURCE_DIR}/FatalStack.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/FatalStack.h
        ${CMAKE_CURRENT_SOURCE_DIR}/MultiSignalSpy.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/MultiSignalSpy.h
        ${CMAKE_CURRENT_SOURCE_DIR}/PropertyTestHelper.h
        ${CMAKE_CURRENT_SOURCE_DIR}/TestEnvironment.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/TestEnvironment.h
        ${CMAKE_CURRENT_SOURCE_DIR}/TestTimeout.h
        ${CMAKE_CURRENT_SOURCE_DIR}/UnitTest.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/UnitTest.h
        ${CMAKE_CURRENT_SOURCE_DIR}/UnitTestBase.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/UnitTestBase.h
        ${CMAKE_CURRENT_SOURCE_DIR}/UnitTestLabels.h
        ${CMAKE_CURRENT_SOURCE_DIR}/UnitTestRunner.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/UnitTestRunner.h
        ${CMAKE_CURRENT_SOURCE_DIR}/UnitTestTileGenerator.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/UnitTestTileGenerator.h
)

if(QGC_ENABLE_TSAN AND LINUX)
    target_sources(
        QGCUnitTests
        PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/QtWaitConditionForTsan.cc
    )
    # The mangled names of QWaitCondition::wait(QMutex*, QDeadlineTimer) and wait(QMutex*, unsigned long)
    target_link_options(
        ${CMAKE_PROJECT_NAME}
        PRIVATE
            "LINKER:--wrap=_ZN14QWaitCondition4waitEP6QMutex14QDeadlineTimer"
            "LINKER:--wrap=_ZN14QWaitCondition4waitEP6QMutexm"
    )
endif()

set_source_files_properties(
    "${CMAKE_CURRENT_SOURCE_DIR}/AllocationTracker.cc"
    TARGET_DIRECTORY
    QGCUnitTests
    PROPERTIES
        SKIP_PRECOMPILE_HEADERS ON
        SKIP_UNITY_BUILD_INCLUSION ON
)

# Includes windows.h
set_source_files_properties(
    "${CMAKE_CURRENT_SOURCE_DIR}/FatalStack.cc"
    TARGET_DIRECTORY
    QGCUnitTests
    PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# The tile UnitTestTileGenerator answers with
qt_add_resources(
    ${CMAKE_PROJECT_NAME} "UnitTestFramework_res"
    PREFIX "/unittest"
    FILES
        notile.png
)

qt_add_resources(
    ${CMAKE_PROJECT_NAME} "UnitTestFramework_qml_res"
    PREFIX "/unittest"
    BASE QmlTesting
    FILES
        QmlTesting/QmlComponentWindow.qml
)

add_subdirectory(BaseClasses)
add_subdirectory(Benchmarking)
add_subdirectory(Fixtures)
add_subdirectory(PropertyTesting)
add_subdirectory(QmlTesting)
add_subdirectory(Tests)
