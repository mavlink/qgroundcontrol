cmake_minimum_required(VERSION 3.25)

# An existing build directory follows a changed default, and keeps an override.

include("${CMAKE_CURRENT_LIST_DIR}/_assert.cmake")

foreach(_required IN ITEMS QGC_MODULE_DIR FIXTURE_SOURCE_DIR WORK_DIR)
    if(NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
        message(FATAL_ERROR "${_required} is required")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
set(_source "${WORK_DIR}/source")
file(COPY "${FIXTURE_SOURCE_DIR}/" DESTINATION "${_source}")

# Configures the build directory <name> with extra arguments and checks the values of the comma-separated <variables>, each followed
# by "|".
function(_qgc_expect_values name variables expected)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -Werror=dev -S "${_source}" -B "${WORK_DIR}/${name}" "-DQGC_MODULE_DIR=${QGC_MODULE_DIR}" "-DQGC_TEST_VARIABLES=${variables}" ${ARGN}
        RESULT_VARIABLE _result
        OUTPUT_VARIABLE _output
        ERROR_VARIABLE _error
    )
    if(NOT _result EQUAL 0)
        message(FATAL_ERROR "Cache default fixture configure failed:\n${_output}${_error}")
    endif()
    file(READ "${WORK_DIR}/${name}/values.txt" _actual)
    qgc_test_assert_streq("${name}" "${expected}" "${_actual}")
endfunction()

# Writes the fixture's build-config.json with <versions>: "<Qt minimum>|<Qt>|<Android SDK>|<Android minimum>|<macOS>|<iOS>".
function(_qgc_write_config versions)
    qgc_test_split(
        "${versions}"
        _qt_minimum
        _qt
        _platform
        _min_sdk
        _macos
        _ios
    )
    qgc_test_build_config()
    foreach(
        _change IN ITEMS "qt|minimum_version|\"${_qt_minimum}\"" "qt|version|\"${_qt}\"" "android|platform|\"${_platform}\"" "android|min_sdk|\"${_min_sdk}\""
                         "apple|macos_deployment_target|\"${_macos}\"" "apple|ios_deployment_target|\"${_ios}\""
    )
        qgc_test_split("${_change}" _section _key _value)
        string(
            JSON
            QGC_BUILD_CONFIG_CONTENT
            SET
            "${QGC_BUILD_CONFIG_CONTENT}"
            ${_section}
            ${_key}
            "${_value}"
        )
    endforeach()
    file(WRITE "${_source}/.github/build-config.json" "${QGC_BUILD_CONFIG_CONTENT}")
endfunction()

_qgc_write_config("6.1.0|6.1.1|30|20|10.0|11.0")

set(_value QGC_TEST_VALUE)
_qgc_expect_values(automatic-update "${_value}" "old|" -DQGC_TEST_DEFAULT=old)
_qgc_expect_values(automatic-update "${_value}" "new|" -DQGC_TEST_DEFAULT=new)

_qgc_expect_values(preserve-custom "${_value}" "custom|" -DQGC_TEST_DEFAULT=old -DQGC_TEST_VALUE=custom)
_qgc_expect_values(preserve-custom "${_value}" "custom|" -DQGC_TEST_DEFAULT=new)

_qgc_expect_values(migrate-legacy "${_value}" "new|" -DQGC_TEST_DEFAULT=new -DQGC_TEST_VALUE=legacy)
_qgc_expect_values(migrate-legacy "${_value}" "legacy|" -DQGC_TEST_DEFAULT=new -DQGC_TEST_VALUE=legacy)

_qgc_expect_values(normal-override "${_value}" "normal|" -DQGC_TEST_DEFAULT=new -DQGC_TEST_NORMAL=normal)

# The defaults that come from build-config.json
set(_tracked
    QGC_QT_MINIMUM_VERSION
    QGC_QT_MAXIMUM_VERSION
    QGC_QT_ANDROID_COMPILE_SDK_VERSION
    QGC_QT_ANDROID_TARGET_SDK_VERSION
    QGC_QT_ANDROID_MIN_SDK_VERSION
    CMAKE_OSX_DEPLOYMENT_TARGET
    QGC_IOS_DEPLOYMENT_TARGET
)
set(_before "6.1.0|6.1.1|30|30|20|10.0|11.0|")
set(_after "6.2.0|6.2.1|31|31|21|10.1|11.1|")
set(_overrides "")
set(_overridden "")
foreach(_var IN LISTS _tracked)
    list(APPEND _overrides "-D${_var}=99.9")
    string(APPEND _overridden "99.9|")
endforeach()
list(JOIN _tracked "," _tracked)

_qgc_expect_values(config-default "${_tracked}" "${_before}")
_qgc_expect_values(config-override "${_tracked}" "${_overridden}" ${_overrides})
_qgc_expect_values(config-overlay QGC_QT_MINIMUM_VERSION "6.0.0|" -DQGC_TEST_OVERLAY=6.0.0)
_qgc_expect_values(config-unrecorded "${_tracked}" "${_before}")

_qgc_write_config("6.2.0|6.2.1|31|21|10.1|11.1")
_qgc_expect_values(config-default "${_tracked}" "${_after}")
_qgc_expect_values(config-override "${_tracked}" "${_overridden}")
_qgc_expect_values(config-overlay QGC_QT_MINIMUM_VERSION "6.0.0|")
# A build directory from before the defaults were recorded has only the values of build-config.json to go by.
_qgc_expect_values(config-unrecorded "${_tracked}" "${_after}" "-U_*_DEFAULT")
