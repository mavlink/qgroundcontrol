include("${CMAKE_CURRENT_LIST_DIR}/../Helpers.cmake")

# Called at configure time and by Ninja to check whether a source edit changes the batches.
function(_qgc_batch_candidates out_var)
    set(_eligible "")
    foreach(_source IN LISTS ARGN)
        get_filename_component(_name "${_source}" NAME_WLE)
        if(NOT EXISTS "${_source}" OR NOT _name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
            continue()
        endif()
        # Keep timed waits parallel even when the suite only needs QCoreApplication.
        file(READ "${_source}" _code)
        string(FIND "\n${_code}\n" "\nUT_REGISTER_TEST_LIGHTWEIGHT(${_name})\n" _registration)
        string(FIND "${_code}" "TestTimeout::" _wait)
        if(NOT _registration EQUAL -1 AND _wait EQUAL -1)
            list(APPEND _eligible "${_name}")
        endif()
    endforeach()
    set(${out_var}
        "${_eligible}"
        PARENT_SCOPE
    )
endfunction()

# Ninja checks the list before deciding whether to regenerate build.ninja.
function(_qgc_track_test_batches)
    get_property(_sources GLOBAL PROPERTY QGC_BATCH_SOURCES)
    if(NOT _sources)
        return()
    endif()
    if(CMAKE_GENERATOR STREQUAL "Ninja")
        set(_file "${CMAKE_BINARY_DIR}/CMakeFiles/QGCTestBatches.txt")
        set(_check "${CMAKE_BINARY_DIR}/CMakeFiles/CheckTestBatches.cmake")
        get_property(_members GLOBAL PROPERTY QGC_BATCH_MEMBERS)
        _qgc_write_if_changed("${_file}" "${_members}")
        configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/CheckTestBatches.cmake.in" "${_check}" @ONLY)
        add_custom_target(
            qgc-check-test-batches
            COMMAND "${CMAKE_COMMAND}" -P "${_check}"
            BYPRODUCTS "${_file}"
            COMMENT "Checking lightweight test batches"
            VERBATIM
        )
        set_property(
            DIRECTORY
            APPEND
            PROPERTY CMAKE_CONFIGURE_DEPENDS "${_file}"
        )
    else()
        set_property(
            DIRECTORY
            APPEND
            PROPERTY CMAKE_CONFIGURE_DEPENDS ${_sources}
        )
    endif()
endfunction()
