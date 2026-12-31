cmake_minimum_required(VERSION 3.25)

# No project autogen step may wait for a linked library: that serialises the build behind the library's compile. Those of
# the core and the programs that link it need the full set of generated headers. The protocol, communications and FactSystem
# libraries only need the dialect and enums. Third-party steps (_deps/) keep CMake's default.
execute_process(
    COMMAND "${NINJA}" -C "${BUILD_DIR}" -t targets all
    RESULT_VARIABLE _result
    OUTPUT_VARIABLE _targets
    ERROR_VARIABLE _error
)
if(NOT _result EQUAL 0)
    message(FATAL_ERROR "Cannot list build targets: ${_error}")
endif()
string(REGEX MATCHALL "[^\n:]+_autogen/timestamp:" _autogen_steps "${_targets}")
list(TRANSFORM _autogen_steps REPLACE ":$" "")
# Ninja also lists each step by absolute path.
list(FILTER _autogen_steps EXCLUDE REGEX "^(/|[A-Za-z]:|_deps/)")
set(_header_readers QGCAppStartup_autogen/timestamp QGCCore_autogen/timestamp "${APP_TARGET}_autogen/timestamp" test/QGCUnitTests_autogen/timestamp)
foreach(_group IN LISTS TEST_GROUPS)
    list(APPEND _header_readers "test/${_group}_autogen/timestamp")
endforeach()
foreach(_step IN LISTS _header_readers)
    if(NOT _step IN_LIST _autogen_steps)
        message(FATAL_ERROR "Found no autogen step ${_step} in ${BUILD_DIR}")
    endif()
endforeach()

execute_process(
    COMMAND "${NINJA}" -C "${BUILD_DIR}" -t query ${_autogen_steps}
    RESULT_VARIABLE _result
    OUTPUT_VARIABLE _graphs
    ERROR_VARIABLE _error
)
if(NOT _result EQUAL 0)
    message(FATAL_ERROR "Cannot inspect autogen dependencies: ${_error}")
endif()
# One section for each step: its name, then its indented inputs and outputs.
string(REGEX MATCHALL "[^\n]+:\n(  [^\n]*\n)+" _graphs "${_graphs}")
list(LENGTH _graphs _graph_count)
list(LENGTH _autogen_steps _autogen_step_count)
if(NOT _graph_count EQUAL _autogen_step_count)
    message(FATAL_ERROR "Expected ${_autogen_step_count} autogen dependency graphs, found ${_graph_count}")
endif()
foreach(_graph IN LISTS _graphs)
    if(_graph MATCHES "\\.(a|lib)(\n|\r)")
        message(FATAL_ERROR "Autogen waits for linked libraries:\n${_graph}")
    endif()
    string(REGEX MATCH "^[^\n:]+" _step "${_graph}")
    if(_step IN_LIST _header_readers)
        if(NOT _graph MATCHES "qgc-analysis-headers")
            message(FATAL_ERROR "Autogen is missing its generated-header prerequisite:\n${_graph}")
        endif()
    elseif(_graph MATCHES "qgc-analysis-headers")
        message(FATAL_ERROR "Autogen waits for generated headers it does not read:\n${_graph}")
    endif()
endforeach()

# Every command a clean build of one target runs, also those behind its direct inputs.
function(_qgc_generates_mavlink out_var target)
    execute_process(
        COMMAND "${NINJA}" -C "${BUILD_DIR}" -t commands "${target}"
        RESULT_VARIABLE _result
        OUTPUT_VARIABLE _commands
        ERROR_VARIABLE _error
    )
    if(NOT _result EQUAL 0)
        message(FATAL_ERROR "Cannot list the commands of ${target}: ${_error}")
    endif()
    set(_generates FALSE)
    if(_commands MATCHES "tools/generators/mavlink_enums\\.py")
        set(_generates TRUE)
    endif()
    set(${out_var}
        "${_generates}"
        PARENT_SCOPE
    )
endfunction()

foreach(
    _step IN
    ITEMS
        QGCCore_autogen/timestamp
        src/QGCVehicle_autogen/timestamp
        src/MAVLink/QGCMAVLink_autogen/timestamp
        src/Comms/QGCComms_autogen/timestamp
        src/FactSystem/QGCFactSystem_autogen/timestamp
        src/FirmwarePlugin/QGCFirmwareFeatures_autogen/timestamp
        src/Vehicle/Commands/QGCVehicleCommands_autogen/timestamp
        src/Vehicle/ComponentInformation/QGCComponentInformation_autogen/timestamp
        src/Vehicle/FactGroups/QGCVehicleFacts_autogen/timestamp
        src/Vehicle/FTP/QGCVehicleFTP_autogen/timestamp
        src/Vehicle/Parameters/QGCVehicleParameters_autogen/timestamp
        src/Vehicle/StateMachine/QGCVehicleStateMachine_autogen/timestamp
        src/Comms/QGCLinkManager_autogen/timestamp
        src/Settings/QGCSettings_autogen/timestamp
        src/GPS/QGCGPS_autogen/timestamp
)
    _qgc_generates_mavlink(_generates "${_step}")
    if(NOT _generates)
        message(FATAL_ERROR "${_step} does not run the MAVLink generators")
    endif()
endforeach()
_qgc_generates_mavlink(_io_generates QGCIO)
if(_io_generates)
    message(FATAL_ERROR "A clean build of QGCIO runs the MAVLink generators")
endif()
message(STATUS "Checked ${_autogen_step_count} autogen steps")
