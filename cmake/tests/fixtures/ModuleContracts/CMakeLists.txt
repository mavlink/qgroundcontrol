cmake_minimum_required(VERSION 3.25)

project(QGCCMakeModuleContracts LANGUAGES NONE)

if(NOT QGC_MODULE_DIR)
    message(FATAL_ERROR "QGC_MODULE_DIR is required")
endif()
if(NOT TEST_CASE)
    message(FATAL_ERROR "TEST_CASE is required")
endif()

# Detecting the compiler takes most of a case's time, so only the cases that compile something, or check compiler options,
# do it
if(TEST_CASE MATCHES "^(compiler-warnings|unity|qml-cache|autogen|sanitizer-project|coverage-(project|clean-without))-"
   OR TEST_CASE MATCHES "^helpers-(big-resources|install-license|moccache-targets|sccache-pch)$"
   OR TEST_CASE MATCHES "^qgc-test-(suites|batches)$"
)
    enable_language(CXX)
endif()

if(TEST_CASE MATCHES "^compiler-warnings-(on|off)$")
    add_executable(${PROJECT_NAME} main.cpp)
    add_library(QGCCore STATIC)
    if(CMAKE_MATCH_1 STREQUAL "on")
        set(QGC_ENABLE_WERROR ON)
    else()
        set(QGC_ENABLE_WERROR OFF)
    endif()
    include("${QGC_MODULE_DIR}/TargetPolicy.cmake")
    qgc_add_module(
        SOURCES
            main.cpp
    )
    get_target_property(_sources QGCCore SOURCES)
    if(NOT "main.cpp" IN_LIST _sources)
        message(FATAL_ERROR "Core module did not register its sources")
    endif()
    get_target_property(_includes QGCCore INCLUDE_DIRECTORIES)
    if(NOT CMAKE_CURRENT_SOURCE_DIR IN_LIST _includes)
        message(FATAL_ERROR "Core module did not register its include directory")
    endif()
    qgc_configure_target(${PROJECT_NAME})

    get_target_property(_warnings_as_errors ${PROJECT_NAME} COMPILE_WARNING_AS_ERROR)
    if(NOT _warnings_as_errors STREQUAL "${QGC_ENABLE_WERROR}")
        message(FATAL_ERROR "COMPILE_WARNING_AS_ERROR should be ${QGC_ENABLE_WERROR}")
    endif()
    get_target_property(_compile_options ${PROJECT_NAME} COMPILE_OPTIONS)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT "-Wall" IN_LIST _compile_options)
        message(FATAL_ERROR "Warning flags should remain enabled when QGC_ENABLE_WERROR is off")
    endif()
    return()
endif()

if(TEST_CASE STREQUAL "compiler-warnings-project-targets")
    set(QGC_ENABLE_WERROR ON)
    include("${QGC_MODULE_DIR}/TargetPolicy.cmake")

    add_executable(${PROJECT_NAME} main.cpp)
    add_library(ProjectLibrary STATIC main.cpp)
    add_library(DependencyLibrary STATIC main.cpp)
    set_target_properties(
        ProjectLibrary
        PROPERTIES
            AUTOMOC ON
    )
    qgc_disable_dependency_warnings(DependencyLibrary)

    qgc_configure_target(${PROJECT_NAME})
    qgc_configure_local_targets()

    get_target_property(_project_configured ProjectLibrary QGC_PROJECT_TARGET_CONFIGURED)
    get_target_property(_dependency_configured DependencyLibrary QGC_PROJECT_TARGET_CONFIGURED)
    get_target_property(_dependency_werror DependencyLibrary COMPILE_WARNING_AS_ERROR)
    if(NOT _project_configured)
        message(FATAL_ERROR "Project library was not configured")
    endif()
    if(_dependency_configured)
        message(FATAL_ERROR "Dependency library was configured as project code")
    endif()
    if(_dependency_werror)
        message(FATAL_ERROR "Dependency library retained warnings-as-errors")
    endif()

    get_target_property(_compile_options ${PROJECT_NAME} COMPILE_OPTIONS)
    get_target_property(_library_compile_options ProjectLibrary COMPILE_OPTIONS)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        foreach(_generated_warning IN ITEMS shadow unused-parameter)
            if(NOT "-Wno-error=${_generated_warning}" IN_LIST _library_compile_options)
                message(FATAL_ERROR "AUTOMOC library lacks generated-code exception: ${_generated_warning}")
            endif()
            if("-Wno-error=${_generated_warning}" IN_LIST _compile_options)
                message(FATAL_ERROR "Main target unexpectedly received library exception: ${_generated_warning}")
            endif()
        endforeach()
    endif()
    set_target_properties(
        ProjectLibrary
        PROPERTIES
            AUTOMOC OFF
    )
    set(_wall_count 0)
    foreach(_option IN LISTS _compile_options)
        if(_option STREQUAL "-Wall")
            math(EXPR _wall_count "${_wall_count} + 1")
        endif()
    endforeach()
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT _wall_count EQUAL 1)
        message(FATAL_ERROR "Project target configuration was not idempotent: -Wall count=${_wall_count}")
    endif()

    # A project directory that adds one below it and a source tree from elsewhere
    set(_sources "${CMAKE_CURRENT_BINARY_DIR}/sources")
    file(WRITE "${_sources}/project/CMakeLists.txt"
         "add_library(Overlay STATIC \"${CMAKE_CURRENT_SOURCE_DIR}/main.cpp\")\nadd_subdirectory(nested)\nadd_subdirectory(\"${_sources}/external\" external)\n"
    )
    file(WRITE "${_sources}/project/nested/CMakeLists.txt" "add_library(NestedLibrary STATIC \"${CMAKE_CURRENT_SOURCE_DIR}/main.cpp\")\nqgc_configure_local_targets()\n")
    file(WRITE "${_sources}/external/CMakeLists.txt" "add_library(ExternalLibrary STATIC \"${CMAKE_CURRENT_SOURCE_DIR}/main.cpp\")\n")
    add_subdirectory("${_sources}/project" project)
    qgc_configure_local_targets("${_sources}/project")
    get_target_property(_overlay_configured Overlay QGC_PROJECT_TARGET_CONFIGURED)
    if(NOT _overlay_configured)
        message(FATAL_ERROR "Custom overlay was not configured")
    endif()
    get_target_property(_nested_configured NestedLibrary QGC_PROJECT_TARGET_CONFIGURED)
    get_target_property(_external_configured ExternalLibrary QGC_PROJECT_TARGET_CONFIGURED)
    if(NOT _nested_configured)
        message(FATAL_ERROR "Library in a nested project directory was not configured")
    endif()
    if(_external_configured)
        message(FATAL_ERROR "Library of an external source tree was configured as project code")
    endif()
    return()
endif()

if(TEST_CASE STREQUAL "unity-project-targets")
    set(QGC_ENABLE_WERROR OFF)
    set(QGC_UNITY_BUILD ON)
    include("${QGC_MODULE_DIR}/TargetPolicy.cmake")

    add_executable(${PROJECT_NAME} main.cpp)
    add_library(ProjectLibrary STATIC main.cpp)
    add_library(OptedOutLibrary STATIC main.cpp)
    add_library(DependencyLibrary STATIC main.cpp)
    set_target_properties(
        OptedOutLibrary
        PROPERTIES
            UNITY_BUILD OFF
    )
    qgc_disable_dependency_warnings(DependencyLibrary)

    qgc_configure_target(${PROJECT_NAME})
    qgc_configure_local_targets()

    foreach(_target IN ITEMS ${PROJECT_NAME} ProjectLibrary)
        get_target_property(_unity ${_target} UNITY_BUILD)
        get_target_property(_batch ${_target} UNITY_BUILD_BATCH_SIZE)
        if(NOT _unity OR NOT _batch EQUAL 16)
            message(FATAL_ERROR "${_target} is not a unity target: UNITY_BUILD=${_unity} batch=${_batch}")
        endif()
    endforeach()
    get_target_property(_opted_out OptedOutLibrary UNITY_BUILD)
    if(_opted_out)
        message(FATAL_ERROR "Unity build overrode a target's own UNITY_BUILD OFF")
    endif()
    get_target_property(_dependency_unity DependencyLibrary UNITY_BUILD)
    if(_dependency_unity)
        message(FATAL_ERROR "Dependency library was built as a unity target")
    endif()

    string(TOLOWER "${PROJECT_NAME}_qmltyperegistrations.cpp" _registrations)
    foreach(_aggregate IN ITEMS "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}_autogen/mocs_compilation.cpp" "${CMAKE_CURRENT_BINARY_DIR}/${_registrations}")
        get_source_file_property(_skip "${_aggregate}" TARGET_DIRECTORY ${PROJECT_NAME} SKIP_UNITY_BUILD_INCLUSION)
        if(NOT _skip)
            message(FATAL_ERROR "Aggregate unit is batched with sources: ${_aggregate}")
        endif()
    endforeach()
    return()
endif()

if(TEST_CASE STREQUAL "qml-cache-groups")
    set(QGC_ENABLE_WERROR OFF)
    include("${QGC_MODULE_DIR}/TargetPolicy.cmake")

    set(_cache_dir "${CMAKE_CURRENT_BINARY_DIR}/.rcc/qmlcache")
    set(_relocated_dir "${CMAKE_CURRENT_BINARY_DIR}/relocated/.rcc/qmlcache")
    set(_expanded "${_relocated_dir}/New_qml.cpp")
    file(WRITE "${_expanded}" "")
    set(_generated)
    set(_names
        A_qml
        B_qml
        C_js
        D_qml
        E_qml
        F_mjs
        G_qml
    )
    foreach(_name IN LISTS _names)
        file(WRITE "${_cache_dir}/${_name}.cpp" "")
        file(WRITE "${_relocated_dir}/${_name}.cpp" "")
        list(APPEND _generated "${_cache_dir}/${_name}.cpp")
        list(APPEND _expanded "${_relocated_dir}/${_name}.cpp")
    endforeach()
    set(_loader "${_cache_dir}/QmlLibrary_qmlcache_loader.cpp")
    set(_registration "${CMAKE_CURRENT_BINARY_DIR}/qmllibrary_qmltyperegistrations.cpp")
    set(_other_loader "${_cache_dir}/ExpandedLibrary_qmlcache_loader.cpp")
    set(_other_registration "${CMAKE_CURRENT_BINARY_DIR}/expandedlibrary_qmltyperegistrations.cpp")
    foreach(_file IN ITEMS "${_loader}" "${_registration}" "${_other_loader}" "${_other_registration}")
        file(WRITE "${_file}" "")
    endforeach()
    add_library(QmlLibrary STATIC main.cpp ${_generated} "${_loader}" "${_registration}")
    add_library(ExpandedLibrary STATIC ${_expanded} "${_other_loader}" "${_other_registration}")
    set_property(SOURCE "${_other_registration}" PROPERTY COMPILE_OPTIONS "$<0:/bigobj>")
    add_library(OptedOutLibrary STATIC ${_generated})
    set_target_properties(
        OptedOutLibrary
        PROPERTIES
            UNITY_BUILD OFF
    )
    add_library(PlainLibrary STATIC main.cpp)
    foreach(_target IN ITEMS QmlLibrary ExpandedLibrary OptedOutLibrary PlainLibrary)
        qgc_configure_target(${_target})
    endforeach()

    get_target_property(_mode QmlLibrary UNITY_BUILD_MODE)
    if(NOT _mode STREQUAL "GROUP")
        message(FATAL_ERROR "Generated QML sources are not compiled in groups: ${_mode}")
    endif()
    # These seven filenames split into groups of five and two. Prepending one file fits without another split.
    set(_groups)
    foreach(_name IN LISTS _names)
        get_source_file_property(_group "${_cache_dir}/${_name}.cpp" TARGET_DIRECTORY QmlLibrary UNITY_GROUP)
        get_source_file_property(_relocated_group "${_relocated_dir}/${_name}.cpp" TARGET_DIRECTORY ExpandedLibrary UNITY_GROUP)
        if(NOT _group OR NOT _group STREQUAL _relocated_group)
            message(FATAL_ERROR "Unstable QML group for ${_name} after insertion and relocation (${_group} to ${_relocated_group})")
        endif()
        list(APPEND _groups "${_group}")
    endforeach()
    list(REMOVE_DUPLICATES _groups)
    list(LENGTH _groups _group_count)
    if(NOT _group_count EQUAL 2)
        message(FATAL_ERROR "Expected seven generated files to split into two groups, got ${_groups}")
    endif()
    get_source_file_property(_loader_group "${_loader}" UNITY_GROUP)
    get_source_file_property(_registration_group "${_registration}" UNITY_GROUP)
    if(NOT _loader_group
       OR NOT _loader_group STREQUAL _registration_group
       OR _loader_group IN_LIST _groups
    )
        message(FATAL_ERROR "The QML loader and type registration should share a separate group")
    endif()
    foreach(_source IN ITEMS main.cpp "${_other_loader}" "${_other_registration}")
        get_source_file_property(_group "${_source}" UNITY_GROUP)
        if(_group)
            message(FATAL_ERROR "Unexpected unity group for ${_source}")
        endif()
    endforeach()
    foreach(_target IN ITEMS OptedOutLibrary PlainLibrary)
        get_target_property(_unity ${_target} UNITY_BUILD)
        if(_unity)
            message(FATAL_ERROR "${_target} should not be a unity target")
        endif()
    endforeach()
    return()
endif()

if(TEST_CASE MATCHES "^autogen-project-targets-(standard|custom)$")
    set(QGC_ENABLE_WERROR OFF)
    # A custom build may add generators, so its moc steps keep waiting for what the target links.
    set(QGC_CUSTOM_BUILD OFF)
    if(CMAKE_MATCH_1 STREQUAL "custom")
        set(QGC_CUSTOM_BUILD ON)
    endif()
    include("${QGC_MODULE_DIR}/TargetPolicy.cmake")

    add_custom_target(own-generator COMMENT "Stand-in for a generator whose headers this library's moc reads")
    add_library(MocLibrary STATIC main.cpp)
    set_target_properties(
        MocLibrary
        PROPERTIES
            AUTOMOC ON
            AUTOGEN_TARGET_DEPENDS own-generator
    )
    qgc_configure_local_targets()

    get_target_property(_origin_depends MocLibrary AUTOGEN_ORIGIN_DEPENDS)
    get_target_property(_target_depends MocLibrary AUTOGEN_TARGET_DEPENDS)
    if(QGC_CUSTOM_BUILD AND NOT _origin_depends)
        message(FATAL_ERROR "A custom build's moc no longer waits for what the target links")
    endif()
    if(NOT QGC_CUSTOM_BUILD AND _origin_depends)
        message(FATAL_ERROR "moc still waits for linked libraries")
    endif()
    if(NOT _target_depends STREQUAL "own-generator")
        message(FATAL_ERROR "The generators that moc waits for changed: ${_target_depends}")
    endif()
    return()
endif()

if(TEST_CASE STREQUAL "coverage-project-targets")
    set(CMAKE_BUILD_TYPE
        Debug
        CACHE STRING "" FORCE
    )
    set(QGC_ENABLE_COVERAGE ON)
    set(QGC_COVERAGE_LINE_THRESHOLD 30)
    set(QGC_COVERAGE_BRANCH_THRESHOLD 20)
    set(QGC_BUILD_TESTING OFF)
    add_executable(${PROJECT_NAME} main.cpp)
    add_library(ProjectLibrary STATIC main.cpp)
    include("${QGC_MODULE_DIR}/modules/Coverage.cmake")
    set(QGC_ENABLE_WERROR OFF)
    include("${QGC_MODULE_DIR}/TargetPolicy.cmake")
    qgc_configure_local_targets()

    get_target_property(_library_compile_options ProjectLibrary COMPILE_OPTIONS)
    get_target_property(_library_link_options ProjectLibrary LINK_OPTIONS)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        set(_expected_coverage_option "$<$<CONFIG:Debug>:--coverage>")
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        set(_expected_coverage_option "$<$<CONFIG:Debug>:--coverage>")
    else()
        return()
    endif()
    if(NOT _expected_coverage_option IN_LIST _library_compile_options)
        message(FATAL_ERROR "Static library lacks coverage instrumentation: ${_library_compile_options}")
    endif()
    if("$<$<CONFIG:Debug>:-g>" IN_LIST _library_compile_options)
        message(FATAL_ERROR "Coverage overrides the CMAKE_<LANG>_FLAGS_DEBUG debug info level")
    endif()
    if(_library_link_options)
        message(FATAL_ERROR "Static library should not receive link options: ${_library_link_options}")
    endif()
    if(GCOVR_EXECUTABLE
       AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU"
       AND NOT "--gcov-ignore-parse-errors=negative_hits.warn_once_per_file" IN_LIST GCOVR_COMMON_ARGS
    )
        message(FATAL_ERROR "GCC coverage must tolerate known negative branch counters")
    endif()
    return()
endif()

if(TEST_CASE STREQUAL "coverage-invalid-threshold")
    set(CMAKE_BUILD_TYPE
        Debug
        CACHE STRING "" FORCE
    )
    set(QGC_ENABLE_COVERAGE ON)
    set(QGC_COVERAGE_LINE_THRESHOLD 101)
    set(QGC_COVERAGE_BRANCH_THRESHOLD 20)
    include("${QGC_MODULE_DIR}/modules/Coverage.cmake")
    return()
endif()

if(TEST_CASE STREQUAL "coverage-clean-without-gcovr")
    set(CMAKE_BUILD_TYPE
        Debug
        CACHE STRING "" FORCE
    )
    set(QGC_ENABLE_COVERAGE ON)
    set(QGC_COVERAGE_LINE_THRESHOLD 30)
    set(QGC_COVERAGE_BRANCH_THRESHOLD 20)
    set(QGC_BUILD_TESTING OFF)
    set(CMAKE_FIND_USE_CMAKE_SYSTEM_PATH OFF)
    set(CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH OFF)
    # Clang also needs llvm-cov, which these settings hide.
    set(LLVM_COV_PATH llvm-cov)
    add_executable(${PROJECT_NAME} main.cpp)
    include("${QGC_MODULE_DIR}/modules/Coverage.cmake")
    if(NOT TARGET coverage-clean)
        message(FATAL_ERROR "coverage-clean must be available without gcovr")
    endif()
    return()
endif()

if(TEST_CASE STREQUAL "coverage-release-request")
    set(CMAKE_BUILD_TYPE
        Release
        CACHE STRING "" FORCE
    )
    set(QGC_ENABLE_COVERAGE ON)
    include("${QGC_MODULE_DIR}/modules/Coverage.cmake")
    return()
endif()

if(TEST_CASE STREQUAL "sanitizer-project-targets")
    set(CMAKE_BUILD_TYPE
        Debug
        CACHE STRING "" FORCE
    )
    set(QGC_ENABLE_ASAN
        ON
        CACHE BOOL "" FORCE
    )
    set(QGC_BUILD_TESTING OFF)
    add_executable(${PROJECT_NAME} main.cpp)
    add_library(ProjectLibrary STATIC main.cpp)
    include("${QGC_MODULE_DIR}/modules/Sanitizers.cmake")
    set(QGC_ENABLE_WERROR OFF)
    include("${QGC_MODULE_DIR}/TargetPolicy.cmake")
    qgc_configure_local_targets()

    get_target_property(_library_compile_options ProjectLibrary COMPILE_OPTIONS)
    get_target_property(_library_link_options ProjectLibrary LINK_OPTIONS)
    set(_expected_sanitizer_option "$<$<CONFIG:Debug,RelWithDebInfo>:-fsanitize=address>")
    if(NOT _expected_sanitizer_option IN_LIST _library_compile_options)
        message(FATAL_ERROR "Static library lacks sanitizer instrumentation: ${_library_compile_options}")
    endif()
    if(_library_link_options)
        message(FATAL_ERROR "Static library should not receive link options: ${_library_link_options}")
    endif()
    return()
endif()

if(TEST_CASE STREQUAL "sanitizer-release-request")
    set(CMAKE_BUILD_TYPE
        Release
        CACHE STRING "" FORCE
    )
    set(QGC_ENABLE_ASAN
        ON
        CACHE BOOL "" FORCE
    )
    set(QGC_BUILD_TESTING OFF)
    include("${QGC_MODULE_DIR}/modules/Sanitizers.cmake")
    return()
endif()

if(TEST_CASE STREQUAL "coverage-clean")
    set(_coverage_dir "${CMAKE_CURRENT_BINARY_DIR}/coverage-data")
    file(MAKE_DIRECTORY "${_coverage_dir}/nested")
    file(WRITE "${_coverage_dir}/one.gcda" "data")
    file(WRITE "${_coverage_dir}/nested/two.profraw" "data")
    execute_process(COMMAND "${CMAKE_COMMAND}" "-DQGC_COVERAGE_BUILD_DIR=${_coverage_dir}" -P "${QGC_MODULE_DIR}/modules/CleanCoverage.cmake" COMMAND_ERROR_IS_FATAL ANY)
    if(EXISTS "${_coverage_dir}/one.gcda" OR EXISTS "${_coverage_dir}/nested/two.profraw")
        message(FATAL_ERROR "Coverage data was not removed")
    endif()
    return()
endif()

if(TEST_CASE STREQUAL "download-timeout-zero")
    include("${QGC_MODULE_DIR}/modules/Download.cmake")
    qgc_resilient_download(
        FILENAME
        invalid.bin
        DESTINATION_DIR
        "${CMAKE_CURRENT_BINARY_DIR}/downloads"
        RESULT_VAR
        _download_result
        URLS
        "https://invalid.example.invalid/invalid.bin"
        TIMEOUT
        0
    )
    return()
endif()

if(TEST_CASE STREQUAL "print-summary-ipo")
    set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
    include("${QGC_MODULE_DIR}/PrintSummary.cmake")
    return()
endif()

if(TEST_CASE MATCHES "^helpers-")
    include("${QGC_MODULE_DIR}/Helpers.cmake")
    include("${QGC_MODULE_DIR}/Launchers.cmake")
    if(TEST_CASE STREQUAL "helpers-cpm-added")
        # CPM names this variable <PackageName>_ADDED.
        # cmake-lint: disable=C0103
        set(Example_ADDED TRUE)
        qgc_require_cpm_added(Example)
    elseif(TEST_CASE STREQUAL "helpers-moccache-targets")
        set(_moccache_launcher "${CMAKE_CURRENT_BINARY_DIR}/moccache-launcher")
        set(_custom_moc "${CMAKE_CURRENT_BINARY_DIR}/custom-moc")
        set_property(GLOBAL PROPERTY QGC_MOCCACHE_EXECUTABLE "${_moccache_launcher}")
        add_library(AutomocTarget STATIC main.cpp)
        add_library(CustomMocTarget STATIC main.cpp)
        add_library(PlainTarget STATIC main.cpp)
        set_target_properties(
            AutomocTarget
            CustomMocTarget
            PROPERTIES
                AUTOMOC ON
        )
        set_property(TARGET CustomMocTarget PROPERTY AUTOMOC_EXECUTABLE "${_custom_moc}")

        qgc_apply_moccache()

        get_target_property(_automoc_launcher AutomocTarget AUTOMOC_EXECUTABLE)
        get_target_property(_custom_launcher CustomMocTarget AUTOMOC_EXECUTABLE)
        get_property(
            _plain_launcher_set
            TARGET PlainTarget
            PROPERTY AUTOMOC_EXECUTABLE
            SET
        )
        if(NOT "${_automoc_launcher}" STREQUAL "${_moccache_launcher}")
            message(FATAL_ERROR "AUTOMOC target did not receive moccache: ${_automoc_launcher}")
        endif()
        if(CMAKE_HOST_WIN32 AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
            get_target_property(_automoc_command_line_limit AutomocTarget AUTOGEN_COMMAND_LINE_LENGTH_MAX)
            if(NOT "${_automoc_command_line_limit}" STREQUAL "7000")
                message(FATAL_ERROR "AUTOMOC target did not receive Windows response-file limit: ${_automoc_command_line_limit}")
            endif()
        endif()
        if(NOT "${_custom_launcher}" STREQUAL "${_custom_moc}")
            message(FATAL_ERROR "Existing AUTOMOC executable was replaced: ${_custom_launcher}")
        endif()
        if(_plain_launcher_set)
            message(FATAL_ERROR "Non-AUTOMOC target received moccache")
        endif()
        set_target_properties(
            AutomocTarget
            CustomMocTarget
            PROPERTIES
                AUTOMOC OFF
        )
    elseif(TEST_CASE STREQUAL "helpers-write-if-changed")
        set(_file "${CMAKE_CURRENT_BINARY_DIR}/write-if-changed.txt")
        file(REMOVE "${_file}")
        _qgc_write_if_changed("${_file}" "first\n")
        # Microseconds so a same-second rewrite is still detected.
        file(TIMESTAMP "${_file}" _first_mtime "%Y-%m-%dT%H:%M:%S.%f" UTC)
        _qgc_write_if_changed("${_file}" "first\n")
        file(TIMESTAMP "${_file}" _second_mtime "%Y-%m-%dT%H:%M:%S.%f" UTC)
        if(NOT _first_mtime STREQUAL _second_mtime)
            message(FATAL_ERROR "Unchanged content rewrote the file: ${_first_mtime} -> ${_second_mtime}")
        endif()
        _qgc_write_if_changed("${_file}" "second\n")
        file(READ "${_file}" _content)
        if(NOT _content STREQUAL "second\n")
            message(FATAL_ERROR "Changed content was not written: ${_content}")
        endif()
    elseif(TEST_CASE STREQUAL "helpers-compile-commands-link")
        if(CMAKE_HOST_WIN32)
            return()
        endif()
        # Configures <source>/<build_name> and expects the link to point to <source>/<expected>.
        function(qgc_expect_compile_commands_link source build_name expected)
            # cmake-lint: disable=C0103
            set(CMAKE_SOURCE_DIR "${source}")
            set(CMAKE_BINARY_DIR "${source}/${build_name}")
            file(WRITE "${CMAKE_BINARY_DIR}/compile_commands.json" "[]")
            qgc_link_compile_commands()
            file(READ_SYMLINK "${source}/compile_commands.json" _target)
            if(NOT _target STREQUAL "${source}/${expected}/compile_commands.json")
                message(FATAL_ERROR "After configuring ${build_name}, compile_commands.json links to ${_target}, not ${expected}")
            endif()
        endfunction()
        set(_source "${CMAKE_CURRENT_BINARY_DIR}/compile-commands-source")
        file(REMOVE_RECURSE "${_source}")
        qgc_expect_compile_commands_link("${_source}" build/release build/release)
        qgc_expect_compile_commands_link("${_source}" build/android build/release)
        file(REMOVE_RECURSE "${_source}/build/release")
        qgc_expect_compile_commands_link("${_source}" build/android build/android)
        qgc_expect_compile_commands_link("${_source}" build build)
        qgc_expect_compile_commands_link("${_source}" build/android build)
    elseif(TEST_CASE STREQUAL "helpers-rcc-launcher")
        # CMake stands in for rcc so the launcher can be executed.
        add_executable(Qt6::rcc IMPORTED)
        set_target_properties(
            Qt6::rcc
            PROPERTIES
                IMPORTED_CONFIGURATIONS RELEASE
                IMPORTED_LOCATION_RELEASE "${CMAKE_COMMAND}"
        )
        set(QT_FEATURE_zstd OFF)
        qgc_config_rcc_launcher()

        if(CMAKE_HOST_WIN32)
            set(_launcher "${CMAKE_CURRENT_BINARY_DIR}/rcc-launcher.cmd")
        else()
            set(_launcher "${CMAKE_CURRENT_BINARY_DIR}/rcc-launcher")
        endif()
        foreach(_property IN ITEMS IMPORTED_LOCATION IMPORTED_LOCATION_RELEASE)
            get_target_property(_location Qt6::rcc ${_property})
            if(NOT "${_location}" STREQUAL "${_launcher}")
                message(FATAL_ERROR "Qt6::rcc ${_property} does not use the launcher: ${_location}")
            endif()
        endforeach()

        if(NOT CMAKE_HOST_WIN32)
            execute_process(
                COMMAND "${CMAKE_COMMAND}" -E env --unset=QT_RCC_SOURCE_DATE_OVERRIDE "${_launcher}" -E environment
                RESULT_VARIABLE _result
                OUTPUT_VARIABLE _environment
            )
            if(NOT _result EQUAL 0 OR NOT _environment MATCHES "(^|\n)QT_RCC_SOURCE_DATE_OVERRIDE=1\n")
                message(FATAL_ERROR "rcc launcher did not pin the timestamp:\n${_environment}")
            endif()
            execute_process(
                COMMAND "${CMAKE_COMMAND}" -E env QT_RCC_SOURCE_DATE_OVERRIDE=42 "${_launcher}" -E environment
                RESULT_VARIABLE _result
                OUTPUT_VARIABLE _environment
            )
            if(NOT _result EQUAL 0 OR NOT _environment MATCHES "(^|\n)QT_RCC_SOURCE_DATE_OVERRIDE=42\n")
                message(FATAL_ERROR "rcc launcher replaced an exported timestamp:\n${_environment}")
            endif()

            # A stand-in rcc that echoes its arguments: the zstd level must come before, so options a
            # resource passes itself still override it.
            set(_echo_rcc "${CMAKE_CURRENT_BINARY_DIR}/echo-rcc")
            file(WRITE "${_echo_rcc}" "#!/bin/sh\necho \"$*\"\n")
            # cmake-lint: disable=E1126
            file(CHMOD "${_echo_rcc}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
            set_target_properties(
                Qt6::rcc
                PROPERTIES
                    IMPORTED_LOCATION ""
                    IMPORTED_LOCATION_RELEASE "${_echo_rcc}"
            )
            set(QT_FEATURE_zstd ON)
            qgc_config_rcc_launcher()
            execute_process(
                COMMAND "${_launcher}" --no-compress in.qrc
                RESULT_VARIABLE _result
                OUTPUT_VARIABLE _arguments
            )
            set(_expected "--compress-algo zstd --compress 9 --no-compress in.qrc\n")
            if(NOT _result EQUAL 0 OR NOT _arguments STREQUAL _expected)
                message(FATAL_ERROR "rcc launcher arguments with zstd: ${_arguments}")
            endif()
        endif()
    elseif(TEST_CASE STREQUAL "helpers-qmlcachegen-launcher")
        # CMake stands in for qmlcachegen so the launcher can be executed.
        add_executable(Qt6::qmlcachegen IMPORTED)
        set_target_properties(
            Qt6::qmlcachegen
            PROPERTIES
                IMPORTED_LOCATION "${CMAKE_COMMAND}"
        )
        set(QGC_CUSTOM_BUILD ON)
        qgc_config_qmlcachegen_launcher()
        get_property(_custom_launcher GLOBAL PROPERTY QGC_QMLCACHEGEN_LAUNCHER)
        if(_custom_launcher)
            message(FATAL_ERROR "Custom builds must keep Qt's own QML generation order")
        endif()
        set(QGC_CUSTOM_BUILD OFF)
        # The files of a stand-in QML module, which the launcher must be created after
        set(_module_files "${CMAKE_CURRENT_BINARY_DIR}/module.qmltypes" "${CMAKE_CURRENT_BINARY_DIR}/qmldir" "${CMAKE_CURRENT_BINARY_DIR}/.qt/module_qml.txt")
        foreach(_file IN LISTS _module_files)
            add_custom_command(
                OUTPUT "${_file}"
                COMMAND "${CMAKE_COMMAND}" -E touch "${_file}"
                COMMENT "Creating ${_file}"
            )
        endforeach()
        add_custom_target(
            module
            DEPENDS ${_module_files}
            COMMENT "Stand-in QML module"
        )
        set_target_properties(
            module
            PROPERTIES
                QT_QML_MODULE_PLUGIN_TYPES_FILE "${CMAKE_CURRENT_BINARY_DIR}/module.qmltypes"
                QT_QML_MODULE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
        )
        add_custom_target(module_copy_qml COMMENT "Stand-in QML file copy")

        qgc_config_qmlcachegen_launcher()
        qgc_order_qmlcachegen()

        get_target_property(_launcher Qt6::qmlcachegen IMPORTED_LOCATION)
        if(NOT CMAKE_GENERATOR MATCHES "Ninja")
            if(NOT _launcher STREQUAL CMAKE_COMMAND)
                message(FATAL_ERROR "The launcher needs Ninja, but replaced qmlcachegen: ${_launcher}")
            endif()
            return()
        endif()
        if(NOT _launcher MATCHES "/qmlcachegen-launcher(\\.cmd)?$" OR EXISTS "${_launcher}")
            message(FATAL_ERROR "qmlcachegen is not a launcher that the build creates: ${_launcher}")
        endif()
        _qgc_get_qml_module_files(_found)
        if(NOT _found STREQUAL _module_files)
            message(FATAL_ERROR "The launcher waits for \"${_found}\" instead of \"${_module_files}\"")
        endif()
        get_property(_template GLOBAL PROPERTY QGC_QMLCACHEGEN_TEMPLATE)
        execute_process(
            COMMAND "${_template}" -E echo "one argument" two
            RESULT_VARIABLE _result
            OUTPUT_VARIABLE _arguments
        )
        if(NOT _result EQUAL 0 OR NOT _arguments STREQUAL "one argument two\n")
            message(FATAL_ERROR "qmlcachegen launcher arguments: ${_arguments}")
        endif()

        # With moccache, the launcher hands the real program and the index to it
        set_property(GLOBAL PROPERTY QGC_MOCCACHE_EXECUTABLE "${CMAKE_CURRENT_BINARY_DIR}/moccache-launcher")
        set(QGC_MOCCACHE_PYTHON "${CMAKE_COMMAND}")
        set_target_properties(
            Qt6::qmlcachegen
            PROPERTIES
                IMPORTED_LOCATION "${CMAKE_COMMAND}"
        )
        qgc_config_qmlcachegen_launcher()
        file(READ "${_template}" _script)
        string(FIND "${_script}" "--qmlcachegen \"${CMAKE_COMMAND}\" \"${CMAKE_BINARY_DIR}/qmlcachegen-index\"" _position)
        if(_position EQUAL -1 OR NOT _script MATCHES "MOCCACHE_BASEDIR")
            message(FATAL_ERROR "qmlcachegen launcher doesn't run moccache: ${_script}")
        endif()
    elseif(TEST_CASE STREQUAL "helpers-big-resources")
        # Stand-in for Qt: two-pass resources create a pass-1 object library unless Qt falls back (Xcode for iOS).
        function(qt_add_resources target resource_name)
            if(NOT resource_name STREQUAL "fallback")
                add_custom_target(${target}_${resource_name} COMMENT "Generating the pass-1 source")
                add_library(${target}_${resource_name}_obj OBJECT main.cpp)
            endif()
        endfunction()
        # Per-configuration IPO properties are only initialized for the configured build type.
        set(CMAKE_BUILD_TYPE Release)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
        add_executable(${PROJECT_NAME} main.cpp)
        qgc_add_big_resources(
            ${PROJECT_NAME} payload
            PREFIX "/"
            FILES
                main.cpp
        )
        qgc_add_big_resources(
            ${PROJECT_NAME} fallback
            PREFIX "/"
            FILES
                main.cpp
        )

        set(_object_library ${PROJECT_NAME}_payload_obj)
        get_target_property(_dependencies ${_object_library} MANUALLY_ADDED_DEPENDENCIES)
        if(NOT "${PROJECT_NAME}_payload" IN_LIST _dependencies)
            message(FATAL_ERROR "The resource object library must wait for rcc pass 1")
        endif()
        foreach(_property INTERPROCEDURAL_OPTIMIZATION INTERPROCEDURAL_OPTIMIZATION_RELEASE UNITY_BUILD)
            get_target_property(_value ${_object_library} ${_property})
            if(_value)
                message(FATAL_ERROR "rcc pass-1 object library keeps ${_property}=${_value}")
            endif()
        endforeach()
    elseif(TEST_CASE STREQUAL "helpers-cache-program-lookup")
        # The cached program is gone. The tools environment's comes before the one on PATH.
        set(_venv "${CMAKE_CURRENT_BINARY_DIR}/tools/.venv/bin/ccache")
        set(_custom_venv "${CMAKE_CURRENT_BINARY_DIR}/venv/bin/ccache")
        set(_host "${CMAKE_CURRENT_BINARY_DIR}/host/ccache")
        set(_path_separator ":")
        if(CMAKE_HOST_WIN32)
            set(_venv "${CMAKE_CURRENT_BINARY_DIR}/tools/.venv/Scripts/ccache.exe")
            set(_custom_venv "${CMAKE_CURRENT_BINARY_DIR}/venv/Scripts/ccache.exe")
            string(APPEND _host ".exe")
            set(_path_separator ";")
        endif()
        # cmake-lint: disable=E1126
        foreach(_program IN ITEMS "${_venv}" "${_custom_venv}" "${_host}")
            # Any program that accepts --version.
            configure_file("${CMAKE_COMMAND}" "${_program}" COPYONLY)
        endforeach()
        # The tools environment is looked up in the source directory.
        set(CMAKE_SOURCE_DIR "${CMAKE_CURRENT_BINARY_DIR}")
        get_filename_component(_host_dir "${_host}" DIRECTORY)
        set(ENV{PATH} "${_host_dir}${_path_separator}$ENV{PATH}")
        set(QGC_CACHE_BACKEND ccache)
        set(QGC_CACHE_PROGRAM
            "${CMAKE_CURRENT_BINARY_DIR}/removed/ccache"
            CACHE FILEPATH "" FORCE
        )
        unset(ENV{QGC_PYTHON_ENV})
        foreach(_expected IN ITEMS "${_venv}" "${_custom_venv}" "${_host}")
            qgc_config_caching()
            if(NOT QGC_CACHE_PROGRAM STREQUAL "${_expected}")
                message(FATAL_ERROR "Expected ${_expected}, got '${QGC_CACHE_PROGRAM}'")
            endif()
            file(REMOVE "${_expected}")
            set(ENV{QGC_PYTHON_ENV} "${CMAKE_CURRENT_BINARY_DIR}/venv")
        endforeach()
    elseif(TEST_CASE STREQUAL "helpers-caching-off")
        # cmake-lint reads DEFINED CACHE{...} as a broken variable reference.
        # cmake-lint: disable=W0106
        # Turning the cache off in an existing build directory must leave no launcher behind.
        set(QGC_CACHE_PROGRAM
            "${CMAKE_CURRENT_BINARY_DIR}/sccache"
            CACHE FILEPATH "" FORCE
        )
        file(WRITE "${QGC_CACHE_PROGRAM}" "")
        qgc_config_caching()
        if(NOT CMAKE_C_COMPILER_LAUNCHER
           OR DEFINED CACHE{CMAKE_C_COMPILER_LAUNCHER}
           OR DEFINED CACHE{CMAKE_CXX_COMPILER_LAUNCHER}
        )
            message(FATAL_ERROR "The compiler launchers must be set for this configure only")
        endif()
    elseif(TEST_CASE STREQUAL "helpers-clang-tidy-off")
        # cmake-lint reads DEFINED CACHE{...} as a broken variable reference.
        # cmake-lint: disable=W0106
        set(QGC_CLANG_TIDY_PROGRAM
            "${CMAKE_COMMAND}"
            CACHE FILEPATH "" FORCE
        )
        set(QGC_ENABLE_CLANG_TIDY ON)
        qgc_config_clang_tidy()
        if(NOT CMAKE_CXX_CLANG_TIDY STREQUAL QGC_CLANG_TIDY_PROGRAM OR DEFINED CACHE{CMAKE_CXX_CLANG_TIDY})
            message(FATAL_ERROR "clang-tidy must be set for this configure only: '${CMAKE_CXX_CLANG_TIDY}'")
        endif()
    elseif(TEST_CASE STREQUAL "helpers-link-report")
        # cmake-lint reads DEFINED CACHE{...} as a broken variable reference.
        # cmake-lint: disable=C0103,W0106
        set(Python3_EXECUTABLE python)
        set(CMAKE_C_LINKER_LAUNCHER chosen)
        set(CMAKE_GENERATOR Ninja)
        qgc_config_link_report()
        list(GET CMAKE_CXX_LINKER_LAUNCHER 0 1 _command)
        if(NOT _command STREQUAL "python;${CMAKE_SOURCE_DIR}/tools/link_launcher.py" OR DEFINED CACHE{CMAKE_CXX_LINKER_LAUNCHER})
            message(FATAL_ERROR "C++ links must run the report for this configure only: '${CMAKE_CXX_LINKER_LAUNCHER}'")
        endif()
        if(NOT CMAKE_C_LINKER_LAUNCHER STREQUAL "chosen")
            message(FATAL_ERROR "The user's linker launcher was replaced: '${CMAKE_C_LINKER_LAUNCHER}'")
        endif()
    elseif(TEST_CASE STREQUAL "helpers-memcheck-options")
        qgc_set_memcheck_options()
        include(CTest)
        file(STRINGS "${CMAKE_BINARY_DIR}/DartConfiguration.tcl" _options REGEX "^MemoryCheckCommandOptions: ")
        file(STRINGS "${CMAKE_BINARY_DIR}/DartConfiguration.tcl" _suppressions REGEX "^MemoryCheckSuppressionFile: ")
        if(NOT _options MATCHES ": --tool=memcheck --leak-check=full " OR NOT _suppressions MATCHES "/valgrind.supp$")
            message(FATAL_ERROR "CTest would not run Valgrind with QGC's options:\n${_options}\n${_suppressions}")
        endif()
    elseif(TEST_CASE STREQUAL "helpers-ccache-pch")
        if(CMAKE_HOST_WIN32)
            return()
        endif()
        # Stand-in ccache that fails (3) when the compile's output already exists.
        set(_fake_ccache "${CMAKE_CURRENT_BINARY_DIR}/fake-ccache/ccache")
        file(WRITE "${_fake_ccache}" "#!/bin/sh\n[ \"$1\" = --version ] && exit 0\n_prev=\n"
                                     "for _arg; do [ \"$_prev\" = -o ] && [ -e \"$_arg\" ] && exit 3; _prev=$_arg; done\nexit 0\n"
        )
        # cmake-lint: disable=E1126
        file(CHMOD "${_fake_ccache}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
        set(QGC_CACHE_PROGRAM
            "${_fake_ccache}"
            CACHE FILEPATH "" FORCE
        )
        qgc_config_caching()
        get_directory_property(_options COMPILE_OPTIONS)
        if(NOT _options MATCHES "CXX_COMPILER_ID:AppleClang,Clang>>:SHELL:-Xclang -fno-pch-timestamp>")
            message(FATAL_ERROR "Clang PCH timestamps are not disabled for cached builds: ${_options}")
        endif()

        set(_pch "${CMAKE_CURRENT_BINARY_DIR}/stale.hxx.gch")
        set(_object "${CMAKE_CURRENT_BINARY_DIR}/stale.o")
        file(WRITE "${_pch}" "stale")
        file(WRITE "${_object}" "stale")
        execute_process(COMMAND "${CMAKE_CURRENT_BINARY_DIR}/ccache-launcher" c++ -x c++-header -c in.hxx -o "${_pch}" RESULT_VARIABLE _result)
        if(NOT _result EQUAL 0 OR EXISTS "${_pch}")
            message(FATAL_ERROR "ccache launcher kept the stale PCH (exit ${_result})")
        endif()
        execute_process(COMMAND "${CMAKE_CURRENT_BINARY_DIR}/ccache-launcher" c++ -c in.cpp -o "${_object}" RESULT_VARIABLE _result)
        if(NOT _result EQUAL 3 OR NOT EXISTS "${_object}")
            message(FATAL_ERROR "ccache launcher deleted a non-header compile's output (exit ${_result})")
        endif()
    elseif(TEST_CASE STREQUAL "helpers-sccache-pch")
        # Configure never runs the cache program it is given.
        set(_fake_sccache "${CMAKE_CURRENT_BINARY_DIR}/fake-sccache/sccache")
        file(WRITE "${_fake_sccache}" "")
        set(QGC_CACHE_PROGRAM
            "${_fake_sccache}"
            CACHE FILEPATH "" FORCE
        )
        qgc_config_caching()
        if(NOT CMAKE_CXX_COMPILER_LAUNCHER STREQUAL _fake_sccache)
            message(FATAL_ERROR "sccache is not the compiler launcher: ${CMAKE_CXX_COMPILER_LAUNCHER}")
        endif()
        add_executable(${PROJECT_NAME} main.cpp)
        target_precompile_headers(${PROJECT_NAME} PRIVATE <vector>)
        get_target_property(_pch_disabled ${PROJECT_NAME} DISABLE_PRECOMPILE_HEADERS)
        if(NOT _pch_disabled)
            message(FATAL_ERROR "sccache builds keep precompiled headers")
        endif()

        # An explicit CMAKE_DISABLE_PRECOMPILE_HEADERS wins over the sccache default.
        function(qgc_expect_explicit_pch_setting_kept)
            # cmake-lint: disable=C0103
            set(CMAKE_DISABLE_PRECOMPILE_HEADERS OFF)
            qgc_config_caching()
            if(CMAKE_DISABLE_PRECOMPILE_HEADERS)
                message(FATAL_ERROR "sccache overrode an explicit CMAKE_DISABLE_PRECOMPILE_HEADERS=OFF")
            endif()
        endfunction()
        qgc_expect_explicit_pch_setting_kept()
    elseif(TEST_CASE STREQUAL "helpers-lto-cache")
        set(QGC_LTO_CACHE_DIR "${CMAKE_CURRENT_BINARY_DIR}/nested/lto-cache")
        file(REMOVE_RECURSE "${QGC_LTO_CACHE_DIR}")
        # Stand-in platform variables stay in this function's scope.
        function(qgc_expect_lto_cache expected platform ipo)
            # cmake-lint: disable=C0103
            unset(APPLE)
            unset(ANDROID)
            set(${platform} ON)
            set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ${ipo})
            set_property(DIRECTORY PROPERTY LINK_OPTIONS "")
            qgc_enable_lto_cache()
            get_property(
                _options
                DIRECTORY
                PROPERTY LINK_OPTIONS
            )
            if(NOT "${_options}" STREQUAL "${expected}")
                message(FATAL_ERROR "${platform} IPO=${ipo}: expected link options '${expected}', got '${_options}'")
            endif()
        endfunction()
        qgc_expect_lto_cache("" LINUX ON)
        qgc_expect_lto_cache("" APPLE OFF)
        qgc_expect_lto_cache("" ANDROID OFF)
        if(EXISTS "${QGC_LTO_CACHE_DIR}")
            message(FATAL_ERROR "A build without the cache created its directory")
        endif()
        qgc_expect_lto_cache("$<$<CONFIG:Release>:LINKER:-cache_path_lto,${QGC_LTO_CACHE_DIR}>" APPLE ON)
        qgc_expect_lto_cache("$<$<CONFIG:Release>:LINKER:--thinlto-cache-dir=${QGC_LTO_CACHE_DIR}>" ANDROID ON)
        if(NOT IS_DIRECTORY "${QGC_LTO_CACHE_DIR}")
            message(FATAL_ERROR "The linker cannot create ${QGC_LTO_CACHE_DIR}")
        endif()
    elseif(TEST_CASE STREQUAL "helpers-msvc-linker")
        set(_fake_lld "${CMAKE_CURRENT_BINARY_DIR}/lld-link.exe")
        file(TOUCH "${_fake_lld}")
        # Stand-in MSVC toolchain variables stay in this function's scope.
        function(qgc_expect_msvc_linker expected use_lld compiler_id ipo linker)
            # cmake-lint: disable=C0103
            set(QGC_USE_LLD_LINK ${use_lld})
            set(CMAKE_CXX_COMPILER_ID ${compiler_id})
            set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE ${ipo})
            set(CMAKE_LINKER_LLD "${linker}")
            unset(CMAKE_LINKER_TYPE)
            qgc_set_msvc_linker()
            if(NOT "${CMAKE_LINKER_TYPE}" STREQUAL "${expected}")
                message(FATAL_ERROR "QGC_USE_LLD_LINK=${use_lld} ${compiler_id} IPO=${ipo} ${linker}: " "expected linker type '${expected}', got '${CMAKE_LINKER_TYPE}'")
            endif()
        endfunction()
        if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
            set(_lld LLD)
        else()
            set(_lld "")
        endif()
        qgc_expect_msvc_linker("${_lld}" ON MSVC OFF "${_fake_lld}")
        qgc_expect_msvc_linker("" OFF MSVC OFF "${_fake_lld}")
        qgc_expect_msvc_linker("" ON GNU OFF "${_fake_lld}")
        qgc_expect_msvc_linker("" ON MSVC ON "${_fake_lld}")
        qgc_expect_msvc_linker("" ON MSVC OFF lld-link)
    elseif(TEST_CASE STREQUAL "helpers-msvc-runtime")
        set(CMAKE_BUILD_TYPE Debug)
        # Compares what a Debug build gets: the runtime, Qt with its two configurations, and a library with none.
        function(qgc_expect_msvc_runtime release_qt expected)
            # cmake-lint: disable=C0103
            set(QGC_USE_RELEASE_QT ${release_qt})
            qgc_set_msvc_runtime()
            add_library(Qt${release_qt} STATIC IMPORTED)
            set_target_properties(
                Qt${release_qt}
                PROPERTIES
                    IMPORTED_CONFIGURATIONS "RELWITHDEBINFO;DEBUG"
                    IMPORTED_LOCATION_RELWITHDEBINFO /Qt6Core
                    IMPORTED_LOCATION_DEBUG /Qt6Cored
            )
            add_library(Plain${release_qt} STATIC IMPORTED)
            set_target_properties(
                Plain${release_qt}
                PROPERTIES
                    IMPORTED_LOCATION /plain
            )
            # Only the generator resolves these, so a mismatch names a target that does not exist, which fails it.
            set(_actual "${CMAKE_MSVC_RUNTIME_LIBRARY} $<TARGET_FILE:Qt${release_qt}> $<TARGET_FILE:Plain${release_qt}>")
            file(
                GENERATE
                OUTPUT "${CMAKE_BINARY_DIR}/release-qt-${release_qt}.txt"
                CONTENT "${_actual} $<TARGET_FILE:$<IF:$<STREQUAL:${_actual},${expected}>,Plain${release_qt},WrongRuntimeOrQt>>"
                CONDITION $<CONFIG:Debug>
            )
        endfunction()
        qgc_expect_msvc_runtime(ON "MultiThreadedDLL /Qt6Core /plain")
        qgc_expect_msvc_runtime(OFF "MultiThreadedDebugDLL /Qt6Cored /plain")
    elseif(TEST_CASE STREQUAL "helpers-cpm-missing")
        qgc_require_cpm_added(Example)
    elseif(TEST_CASE STREQUAL "helpers-cpm-invalid-name")
        qgc_require_cpm_added("invalid-name")
    elseif(TEST_CASE STREQUAL "helpers-json-unknown-argument")
        add_library(QGCCore STATIC main.cpp)
        qgc_add_json_resources(resources TYPO value)
    elseif(TEST_CASE STREQUAL "helpers-json-escaped-pattern")
        add_library(QGCCore STATIC main.cpp)
        qgc_add_json_resources(resources PATTERN [[..\outside\*.json]])
    elseif(TEST_CASE STREQUAL "helpers-install-license")
        # Calls qgc_install_license() as the build for <platform> (cmake/Toolchain.cmake, Android) does
        # cmake-lint: disable=C0103
        function(qgc_install_license_on platform name license)
            set(${platform} TRUE)
            set(QGC_ANDROID_EXTRA_ASSETS_DIR "${CMAKE_CURRENT_BINARY_DIR}/extra_assets")
            qgc_install_license(${name} "${license}")
        endfunction()

        add_executable(${PROJECT_NAME} main.cpp)
        set(_license "${CMAKE_CURRENT_BINARY_DIR}/LICENSE")
        file(WRITE "${_license}" "Example licence\n")
        qgc_install_license(example "${_license}")
        qgc_install_license_on(MACOS example-macos "${_license}")

        set(_staged "${CMAKE_CURRENT_BINARY_DIR}/extra_assets/licenses/example")
        file(WRITE "${_staged}/STALE" "")
        qgc_install_license_on(ANDROID example "${_license}")
        if(NOT EXISTS "${_staged}/LICENSE" OR EXISTS "${_staged}/STALE")
            message(FATAL_ERROR "qgc_install_license should stage exactly the licence files for the APK")
        endif()

        qgc_install_license_on(IOS example-ios "${_license}")
        get_source_file_property(_location "${_license}" TARGET_DIRECTORY ${PROJECT_NAME} MACOSX_PACKAGE_LOCATION)
        if(NOT _location STREQUAL "licenses/example-ios")
            message(FATAL_ERROR "qgc_install_license should put the licence in the iOS bundle, not '${_location}'")
        endif()
    elseif(TEST_CASE STREQUAL "helpers-license-missing-file")
        qgc_install_license(example "${CMAKE_CURRENT_BINARY_DIR}/missing/LICENSE")
    else()
        message(FATAL_ERROR "Unknown helper TEST_CASE: ${TEST_CASE}")
    endif()
    return()
endif()

if(TEST_CASE STREQUAL "python-venv-stale-cache")
    set(ENV{QGC_PYTHON_ENV} "${CMAKE_CURRENT_BINARY_DIR}/missing-venv")
    set(QGC_AUTO_PYTHON_VENV
        OFF
        CACHE BOOL "" FORCE
    )
    # These are canonical FindPython cache variable names.
    # cmake-lint: disable=C0103
    set(Python3_EXECUTABLE
        "${CMAKE_CURRENT_BINARY_DIR}/missing/python"
        CACHE FILEPATH "" FORCE
    )
    set(Python_EXECUTABLE
        "${CMAKE_CURRENT_BINARY_DIR}/missing/python"
        CACHE FILEPATH "" FORCE
    )
    include("${QGC_MODULE_DIR}/modules/PythonVenv.cmake")
    if(DEFINED CACHE{Python3_EXECUTABLE} OR DEFINED CACHE{Python_EXECUTABLE})
        message(FATAL_ERROR "Stale Python interpreter cache entries were not cleared")
    endif()
    return()
endif()

if(TEST_CASE STREQUAL "python-venv-missing-uv" OR TEST_CASE STREQUAL "python-venv-fetch-uv")
    # No environment to reuse, and nowhere for find_program to look for uv.
    set(_venv "${CMAKE_CURRENT_BINARY_DIR}/missing-venv")
    set(ENV{QGC_PYTHON_ENV} "${_venv}")
    foreach(_search IN ITEMS PACKAGE_ROOT_PATH CMAKE_PATH CMAKE_ENVIRONMENT_PATH SYSTEM_ENVIRONMENT_PATH CMAKE_SYSTEM_PATH)
        set(CMAKE_FIND_USE_${_search} OFF)
    endforeach()
    # No uv is pinned for this host.
    set(QGC_BUILD_CONFIG_CONTENT [[{"tools": {"uv": {"sha256": {}}}}]])
    if(TEST_CASE STREQUAL "python-venv-missing-uv" OR NOT CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
        if(TEST_CASE STREQUAL "python-venv-missing-uv")
            include("${QGC_MODULE_DIR}/modules/PythonVenv.cmake")
        endif()
        return()
    endif()

    # A release archive already downloaded, whose uv only creates the environment's interpreter.
    cmake_host_system_information(RESULT _arch QUERY OS_PLATFORM)
    file(STRINGS "${QGC_MODULE_DIR}/../tools/pyproject.toml" _version REGEX "^required-version")
    string(REGEX MATCH "[0-9.]+" _version "${_version}")
    set(CMAKE_SOURCE_DIR "${CMAKE_CURRENT_BINARY_DIR}/checkout")
    set(_download_dir "${CMAKE_SOURCE_DIR}/.cache/uv/${_version}")
    set(_name "uv-${_arch}-unknown-linux-gnu")
    set(_uv "${CMAKE_CURRENT_BINARY_DIR}/release/${_name}/uv")
    file(REMOVE_RECURSE "${CMAKE_SOURCE_DIR}" "${_venv}")
    file(MAKE_DIRECTORY "${_download_dir}")
    file(WRITE "${_uv}" "#!/bin/sh\nmkdir -p '${_venv}/bin' && ln -s /bin/true '${_venv}/bin/python'\n")
    # cmake-lint: disable=E1126
    file(CHMOD "${_uv}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E tar czf "${_download_dir}/${_name}.tar.gz" "${_name}" WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/release" COMMAND_ERROR_IS_FATAL ANY
    )
    file(SHA256 "${_download_dir}/${_name}.tar.gz" _sha256)
    set(QGC_BUILD_CONFIG_CONTENT "{\"tools\": {\"uv\": {\"repository\": \"example/uv\", \"sha256\": {\"linux-${_arch}\": \"${_sha256}\"}}}}")
    include("${QGC_MODULE_DIR}/modules/PythonVenv.cmake")
    if(NOT Python3_EXECUTABLE STREQUAL "${_venv}/bin/python")
        message(FATAL_ERROR "The downloaded uv did not create the environment: '${Python3_EXECUTABLE}'")
    endif()
    return()
endif()

if(TEST_CASE MATCHES "^qml-codegen-")
    include("${QGC_MODULE_DIR}/modules/QGCQmlCodegen.cmake")

    if(TEST_CASE MATCHES "^qml-codegen-configure-")
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
    elseif(NOT TEST_CASE STREQUAL "qml-codegen-missing-python")
        add_executable(Python3::Interpreter IMPORTED)
        set_target_properties(
            Python3::Interpreter
            PROPERTIES
                IMPORTED_LOCATION "${CMAKE_COMMAND}"
        )
    endif()

    if(TEST_CASE STREQUAL "qml-codegen-valid")
        qgc_add_qml_codegen(
            generate_qml
            GENERATOR_MODULE generator.module
            OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated"
            QML_NAMES Example.qml Nested/Other.qml
        )
        if(NOT TARGET generate_qml)
            message(FATAL_ERROR "Code generation target was not created")
        endif()
        if(NOT generate_qml_OUTPUTS STREQUAL "${CMAKE_CURRENT_BINARY_DIR}/generated/Example.qml;${CMAKE_CURRENT_BINARY_DIR}/generated/Nested/Other.qml")
            message(FATAL_ERROR "Unexpected generated QML output list: ${generate_qml_OUTPUTS}")
        endif()
    elseif(TEST_CASE STREQUAL "qml-codegen-configure-valid")
        qgc_add_qml_codegen(
            generate_qml GENERATE_AT_CONFIGURE
            GENERATOR_MODULE qml_generator
            OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated"
            QML_NAMES Example.qml Nested/Other.qml
            EXTRA_ARGS --write-output Example.qml --write-output Nested/Other.qml
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/qml_generator.py"
            BUILD_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
        )
        get_property(
            _configure_depends
            DIRECTORY
            PROPERTY CMAKE_CONFIGURE_DEPENDS
        )
        if(NOT "${CMAKE_CURRENT_SOURCE_DIR}/qml_generator.py" IN_LIST _configure_depends OR "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp" IN_LIST _configure_depends)
            message(FATAL_ERROR "Only DEPENDS should be configure dependencies: ${_configure_depends}")
        endif()
    elseif(TEST_CASE STREQUAL "qml-codegen-configure-list-outputs")
        qgc_add_qml_codegen(
            generate_qml GENERATE_AT_CONFIGURE LIST_OUTPUTS
            GENERATOR_MODULE qml_generator
            OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated"
            EXTRA_ARGS --write-output Example.qml --write-output Nested/Other.qml
        )
        if(NOT generate_qml_OUTPUTS STREQUAL "${CMAKE_CURRENT_BINARY_DIR}/generated/Example.qml;${CMAKE_CURRENT_BINARY_DIR}/generated/Nested/Other.qml")
            message(FATAL_ERROR "Unexpected listed QML output list: ${generate_qml_OUTPUTS}")
        endif()
    elseif(TEST_CASE STREQUAL "qml-codegen-list-outputs-with-names")
        qgc_add_qml_codegen(
            generate_qml LIST_OUTPUTS
            GENERATOR_MODULE generator.module
            OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated"
            QML_NAMES Example.qml
        )
    elseif(TEST_CASE STREQUAL "qml-codegen-configure-missing-output")
        qgc_add_qml_codegen(
            generate_qml GENERATE_AT_CONFIGURE
            GENERATOR_MODULE qml_generator
            OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated"
            QML_NAMES Example.qml
        )
    elseif(TEST_CASE STREQUAL "qml-codegen-missing-names")
        qgc_add_qml_codegen(
            generate_qml
            GENERATOR_MODULE generator.module
            OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated"
        )
    elseif(TEST_CASE STREQUAL "qml-codegen-missing-python")
        qgc_add_qml_codegen(
            generate_qml
            GENERATOR_MODULE generator.module
            OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated"
            QML_NAMES Example.qml
        )
    elseif(TEST_CASE STREQUAL "qml-codegen-unknown-argument")
        qgc_add_qml_codegen(
            generate_qml TYPO value
            GENERATOR_MODULE generator.module
            OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated"
            QML_NAMES Example.qml
        )
    elseif(TEST_CASE STREQUAL "qml-codegen-duplicate-output")
        qgc_add_qml_codegen(
            generate_qml
            GENERATOR_MODULE generator.module
            OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated"
            QML_NAMES Example.qml Example.qml
        )
    elseif(TEST_CASE STREQUAL "qml-codegen-escaped-output")
        qgc_add_qml_codegen(
            generate_qml
            GENERATOR_MODULE generator.module
            OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated"
            QML_NAMES ../Example.qml
        )
    elseif(TEST_CASE STREQUAL "qml-codegen-output-outside-build")
        qgc_add_qml_codegen(
            generate_qml
            GENERATOR_MODULE generator.module
            OUTPUT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/generated"
            QML_NAMES Example.qml
        )
    elseif(TEST_CASE STREQUAL "qml-codegen-build-depends-overlap")
        qgc_add_qml_codegen(
            generate_qml
            GENERATOR_MODULE generator.module
            OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated"
            QML_NAMES Example.qml
            DEPENDS input.json
            BUILD_DEPENDS input.json
        )
    else()
        message(FATAL_ERROR "Unknown QML codegen TEST_CASE: ${TEST_CASE}")
    endif()
    return()
endif()

if(TEST_CASE MATCHES "^qgc-test-")
    # Registered but never run
    if(TEST_CASE MATCHES "^qgc-test-(suites|batches)$")
        add_executable(QGCUnitTests)
    else()
        add_executable(QGCUnitTests IMPORTED)
        set_target_properties(
            QGCUnitTests
            PROPERTIES
                IMPORTED_LOCATION "${CMAKE_COMMAND}"
        )
    endif()
    set(QGC_BUILD_TESTING ON)
    if(TEST_CASE STREQUAL "qgc-test-invalid-parallel-level")
        set(QGC_TEST_PARALLEL_LEVEL
            0
            CACHE STRING "" FORCE
        )
    elseif(TEST_CASE STREQUAL "qgc-test-invalid-batch-size")
        set(QGC_TEST_BATCH_SIZE 0)
    endif()
    include(CTest)
    include("${QGC_MODULE_DIR}/QGCTest.cmake")

    if(TEST_CASE STREQUAL "qgc-test-timeout-zero")
        add_qgc_test(TimeoutZero TIMEOUT 0 LABELS Unit)
        get_test_property(TimeoutZero TIMEOUT _timeout)
        if(NOT _timeout STREQUAL "0")
            message(FATAL_ERROR "TIMEOUT 0 was not preserved: ${_timeout}")
        endif()
        get_test_property(TimeoutZero ENVIRONMENT _environment)
        if(_environment MATCHES "QTEST_FUNCTION_TIMEOUT")
            message(FATAL_ERROR "A test without a timeout limits its functions: ${_environment}")
        endif()
    elseif(TEST_CASE STREQUAL "qgc-test-timeout-order")
        file(READ "${QGC_MODULE_DIR}/../test/UnitTestFramework/TestTimeout.h" _header)
        if(NOT _header MATCHES "longDuration\\(\\)[^?]*\\? ([0-9]+)")
            message(FATAL_ERROR "The long wait on CI was not found in TestTimeout.h")
        endif()
        set(_long_wait ${CMAKE_MATCH_1})

        add_qgc_test("First;Second" LIGHTWEIGHT LABELS Unit)
        add_qgc_test(UnitSuite LABELS Unit)
        add_qgc_test(IntegrationSuite LABELS Integration)
        add_qgc_test(SlowSuite LABELS Integration Slow)
        add_qgc_test(OtherSuite)
        foreach(_test IN ITEMS First.Second UnitSuite IntegrationSuite SlowSuite OtherSuite)
            get_test_property(${_test} TIMEOUT _timeout)
            get_test_property(${_test} ENVIRONMENT _environment)
            if(NOT _environment MATCHES "QTEST_FUNCTION_TIMEOUT=([0-9]+)")
                message(FATAL_ERROR "${_test} does not limit its functions: ${_environment}")
            endif()
            math(EXPR _report_time "${CMAKE_MATCH_1} - ${_long_wait}")
            math(EXPR _trace_time "${_timeout} * 1000 - ${CMAKE_MATCH_1}")
            if(_report_time LESS 15000 OR _trace_time LESS 30000)
                message(FATAL_ERROR "${_test}: Qt Test aborts ${_report_time} ms after a long wait can fail, and CTest kills it ${_trace_time} ms later")
            endif()
        endforeach()
    elseif(TEST_CASE STREQUAL "qgc-test-unknown-argument")
        add_qgc_test(UnknownArgument TYPO value)
    elseif(TEST_CASE STREQUAL "qgc-test-missing-timeout")
        add_qgc_test(MissingTimeout TIMEOUT)
    elseif(TEST_CASE STREQUAL "qgc-test-unsafe-name")
        add_qgc_test("../UnsafeName")
    elseif(TEST_CASE STREQUAL "qgc-test-costs")
        include("${QGC_MODULE_DIR}/tests/_assert.cmake")
        set(COST_FILE "${CMAKE_CURRENT_BINARY_DIR}/recent.txt")
        set(_seed "${CMAKE_CURRENT_BINARY_DIR}/CTestCostData.txt")
        set(_original "Short 120 0.25\nSlow.2 83 19.2\n---\nShort\n")
        file(WRITE "${_seed}" "${_original}")
        file(REMOVE "${COST_FILE}")
        include("${QGC_MODULE_DIR}/RecentTestCosts.cmake")
        file(READ "${COST_FILE}" _actual)
        qgc_test_assert_streq("initial costs" "Short 0 0.25\nSlow.2 0 19.2\n---\nShort\n" "${_actual}")
        file(WRITE "${COST_FILE}" "Slow.2 2 7.5\nShort 0 0.25\n---\nSlow.2\n")
        include("${QGC_MODULE_DIR}/RecentTestCosts.cmake")
        file(READ "${COST_FILE}" _actual)
        qgc_test_assert_streq("recent costs" "Slow.2 1 7.5\nShort 0 0.25\n---\nSlow.2\n" "${_actual}")
        file(READ "${_seed}" _actual)
        qgc_test_assert_streq("original CTest history" "${_original}" "${_actual}")
    elseif(TEST_CASE STREQUAL "qgc-test-shards")
        add_qgc_test(Sharded SHARDS 3 LABELS Unit)
        foreach(_shard 1 2 3)
            get_test_property(Sharded.${_shard} LABELS _labels)
            if(NOT _labels STREQUAL "Unit")
                message(FATAL_ERROR "Shard ${_shard} was not registered with its labels: ${_labels}")
            endif()
        endforeach()
        get_test_property(Sharded LABELS _unsharded_labels)
        if(NOT _unsharded_labels STREQUAL "NOTFOUND")
            message(FATAL_ERROR "SHARDS also registered the unsharded test")
        endif()
    elseif(TEST_CASE STREQUAL "qgc-test-invalid-shards")
        add_qgc_test(InvalidShards SHARDS 1)
    elseif(TEST_CASE STREQUAL "qgc-test-processors")
        add_qgc_test(Waiting LABELS Unit)
        set(QGC_TEST_PROCESSORS 2)
        add_qgc_test(Busy LABELS Unit)
        add_qgc_test(Busier LABELS Unit PROCESSORS 3)
        foreach(_expected Waiting:1 Busy:2 Busier:3)
            string(REPLACE ":" ";" _expected "${_expected}")
            list(GET _expected 0 _test)
            list(GET _expected 1 _slots)
            get_test_property(${_test} PROCESSORS _processors)
            if(NOT _processors STREQUAL _slots)
                message(FATAL_ERROR "${_test} takes ${_processors} slots instead of ${_slots}")
            endif()
        endforeach()
    elseif(TEST_CASE STREQUAL "qgc-test-suites")
        add_qgc_test_suites(
            FirstTest
            Nested/SecondTest
            LABELS Unit Vehicle
            TIMEOUT 7
        )
        foreach(_suite FirstTest SecondTest)
            get_test_property(${_suite} LABELS _labels)
            get_test_property(${_suite} TIMEOUT _timeout)
            if(NOT _labels STREQUAL "Unit;Vehicle" OR NOT _timeout STREQUAL "7")
                message(FATAL_ERROR "${_suite} was not registered with its options: ${_labels}, ${_timeout}")
            endif()
            get_test_property(${_suite} ENVIRONMENT _environment)
            if(NOT "QTEST_FUNCTION_TIMEOUT=4666" IN_LIST _environment)
                message(FATAL_ERROR "${_suite} does not limit its functions by its timeout: ${_environment}")
            endif()
            if(_environment MATCHES "QT_LOGGING_RULES")
                message(FATAL_ERROR "${_suite} hides log messages from the strict log check: ${_environment}")
            endif()
        endforeach()
        get_target_property(_sources QGCUnitTests SOURCES)
        if(NOT _sources STREQUAL "FirstTest.cc;FirstTest.h;Nested/SecondTest.cc;Nested/SecondTest.h")
            message(FATAL_ERROR "The suites' sources were not added: ${_sources}")
        endif()
        # The files do not exist, so the target must not reach the generate step.
        set_property(TARGET QGCUnitTests PROPERTY SOURCES main.cpp)
    elseif(TEST_CASE STREQUAL "qgc-test-batches")
        set(QGC_TEST_BATCH_SIZE 2)
        add_qgc_test_suites(
            Regular
            LIGHTWEIGHT
                Nested/First
                Second
                Third
            SEPARATE Waiting
            LABELS Unit Utilities
        )
        add_qgc_test_suites(
            LIGHTWEIGHT
                Locked
                Other
            LABELS Unit
            RESOURCE_LOCK MockLink
        )
        set_property(TARGET QGCUnitTests PROPERTY SOURCES main.cpp)
        get_property(
            _tests
            DIRECTORY
            PROPERTY TESTS
        )
        list(SORT _tests)
        if(NOT _tests STREQUAL "First.Second;Locked;Other;Regular;Third;Waiting")
            message(FATAL_ERROR "Unexpected test batches: ${_tests}")
        endif()
        get_test_property(First.Second LABELS _labels)
        get_test_property(First.Second TIMEOUT _timeout)
        get_test_property(First.Second ENVIRONMENT _environment)
        if(NOT _labels STREQUAL "Unit;Utilities"
           OR NOT _timeout STREQUAL "240"
           OR NOT "QTEST_FUNCTION_TIMEOUT=80000" IN_LIST _environment
        )
            message(FATAL_ERROR "Unexpected batch properties: ${_labels}, ${_timeout}, ${_environment}")
        endif()
        get_property(_entries GLOBAL PROPERTY QGC_TEST_LABEL_ENTRIES)
        foreach(_suite IN ITEMS First Second)
            if(NOT _entries MATCHES "QStringLiteral\\(\"${_suite}\"\\)")
                message(FATAL_ERROR "Missing runtime labels for ${_suite}: ${_entries}")
            endif()
        endforeach()
        get_property(_lightweight GLOBAL PROPERTY QGC_TEST_LIGHTWEIGHT_ENTRIES)
        string(REGEX MATCHALL "[A-Za-z]+\"" _lightweight "${_lightweight}")
        if(NOT _lightweight STREQUAL "First\";Second\";Waiting\";Third\";Locked\";Other\"")
            message(FATAL_ERROR "Unexpected lightweight suites: ${_lightweight}")
        endif()
    elseif(TEST_CASE STREQUAL "qgc-test-suites-without-labels")
        add_qgc_test_suites(UnlabelledTest)
    else()
        message(FATAL_ERROR "Unknown QGC test TEST_CASE: ${TEST_CASE}")
    endif()
    return()
endif()

# A stand-in for a system libarchive: a header whose decoder versions say what the case needs, or a library that is not
# there to link
if(TEST_CASE MATCHES "^libarchive-decoders-(present|missing|unbuildable|mixed)$")
    set(_libarchive "${CMAKE_MATCH_1}")
    enable_language(C)
    set(_zlib_version "\"1.3\"")
    if(_libarchive STREQUAL "missing")
        set(_zlib_version "0")
    endif()
    file(
        WRITE "${CMAKE_CURRENT_BINARY_DIR}/libarchive/archive.h"
        "static const char* archive_zlib_version(void) { return ${_zlib_version}; }
static const char* archive_liblzma_version(void) { return \"5.8\"; }
"
    )
    add_library(StandInLibArchive INTERFACE IMPORTED)
    set_target_properties(
        StandInLibArchive
        PROPERTIES
            INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}/libarchive"
    )
    if(_libarchive STREQUAL "unbuildable")
        set_target_properties(
            StandInLibArchive
            PROPERTIES
                INTERFACE_LINK_LIBRARIES qgc_no_such_libarchive
        )
    endif()
    include("${QGC_MODULE_DIR}/modules/LibArchiveDecoders.cmake")
    if(_libarchive STREQUAL "mixed")
        # A system libarchive beside a bundled zlib: try_run() cannot link a target this project builds
        file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/zlib.c" "int qgc_bundled_zlib(void) { return 0; }\n")
        add_library(BundledZlib STATIC "${CMAKE_CURRENT_BINARY_DIR}/zlib.c")
        add_library(Bundled::Zlib ALIAS BundledZlib)
        qgc_check_libarchive_decoders(StandInLibArchive Bundled::Zlib)
    else()
        qgc_check_libarchive_decoders(StandInLibArchive NoSuchZlibTarget)
    endif()
    return()
endif()

message(FATAL_ERROR "Unknown TEST_CASE: ${TEST_CASE}")
