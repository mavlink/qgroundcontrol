# ----------------------------------------------------------------------------
# Qt Quick Test (QML Testing)
# ----------------------------------------------------------------------------
if(TARGET Qt6::QuickTest)
    target_link_libraries(QGCUnitTests PRIVATE Qt6::QuickTest)
else()
    message(WARNING "Qt6::QuickTest not found - QML testing disabled")
    return()
endif()

target_sources(
    QGCUnitTests
    PRIVATE
        QmlComponentFixture.cc
        QmlComponentFixture.h
        QmlComponentTest.h
        QmlFactory.cc
        QmlFactory.h
        QmlItems.cc
        QmlItems.h
        QmlTesting.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Dedicated out-of-process Qt Quick Test executable.
# This runs tst_*.qml files through quick_test_main(), which cannot run
# in-process inside the standard UnitTest harness.
add_executable(QGCQmlQuickTests ${CMAKE_CURRENT_SOURCE_DIR}/QmlQuickTestMain.cc)

target_link_libraries(
    QGCQmlQuickTests
    PRIVATE
        Qt6::QuickTest
        Qt6::Qml
        Qt6::Gui
        Qt6::Quick
)

target_compile_definitions(QGCQmlQuickTests PRIVATE QUICK_TEST_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")

add_test(
    NAME QmlQuickTests
    COMMAND $<TARGET_FILE:QGCQmlQuickTests> -platform offscreen
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
)

# Marks warnings for FAIL_REGULAR_EXPRESSION: Qt Test's own QWARN is missing from those logged while a test file loads
set(_qml_quick_test_message_pattern "%{if-warning}WARNING: %{endif}%{if-critical}CRITICAL: %{endif}%{if-category}%{category}: %{endif}%{message}")
set(_qml_quick_test_environment "QT_QPA_PLATFORM=offscreen" "QT_QUICK_BACKEND=software" "QT_LOGGING_RULES=*.debug=false" "QML2_IMPORT_PATH=${CMAKE_BINARY_DIR}/qml"
                                "QT_MESSAGE_PATTERN=${_qml_quick_test_message_pattern}"
)
set_tests_properties(
    QmlQuickTests
    PROPERTIES
        LABELS "Unit;QML"
        TIMEOUT ${QGC_TEST_TIMEOUT_UNIT}
        ENVIRONMENT "${_qml_quick_test_environment}"
        FAIL_REGULAR_EXPRESSION "FAIL!;WARNING: ;CRITICAL: ;QFATAL;Segmentation fault;ASSERT"
)

foreach(_check_target check check-unit check-fast check-ci)
    if(TARGET ${_check_target})
        add_dependencies(${_check_target} QGCQmlQuickTests)
    endif()
endforeach()

qgc_configure_local_targets()
