# ----------------------------------------------------------------------------
# QGroundControl Compiler Warnings Configuration
# Sets warning levels and treats warnings as errors for QGC source code
# while allowing more lenient settings for third-party dependencies
# ----------------------------------------------------------------------------

include_guard(GLOBAL)

include(CheckCompilerFlag)
include(CMakePushCheckState)

# Adds -Wno-<warning> to `target` when the compiler knows -W<warning>.
function(qgc_add_optional_no_warning target scope warning)
    if(NOT TARGET "${target}")
        message(FATAL_ERROR "QGC: qgc_add_optional_no_warning: Target '${target}' does not exist")
    endif()
    string(MAKE_C_IDENTIFIER "QGC_HAVE_W_${warning}" _var)
    cmake_push_check_state(RESET)
    check_compiler_flag(CXX "-W${warning}" ${_var})
    cmake_pop_check_state()
    if(${_var})
        target_compile_options(${target} ${scope} "-Wno-${warning}")
    endif()
endfunction()

# ----------------------------------------------------------------------------
# QGC Warning Flags for Main Source Code
# ----------------------------------------------------------------------------
function(qgc_set_warning_flags target)
    if(NOT TARGET "${target}")
        message(FATAL_ERROR "QGC: qgc_set_warning_flags: Target '${target}' does not exist")
    endif()

    set_target_properties(
        ${target}
        PROPERTIES
            COMPILE_WARNING_AS_ERROR ${QGC_ENABLE_WERROR}
    )

    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(
            ${target} PRIVATE
            -Wall # Enable common warnings
            -Wextra # Enable extra warnings
            -Wshadow # Warn about variable shadowing
            -Wthread-safety # Check the lock annotations of QGCMutex.h
            #-Wnon-virtual-dtor          # Warn about non-virtual destructors
            #-Wold-style-cast            # Warn about C-style casts
            #-Wcast-align                # Warn about pointer cast alignment
            #-Wunused                    # Warn about unused entities
            #-Woverloaded-virtual        # Warn about overloaded virtual functions
            #-Wsign-conversion           # Warn about sign conversions
            #-Wmisleading-indentation    # Warn about misleading indentation
            #-Wduplicated-cond           # Warn about duplicated conditions (GCC/Clang 14+)
            #-Wduplicated-branches       # Warn about duplicated branches (GCC/Clang 14+)
            #-Wnull-dereference          # Warn about null pointer dereferences
            #-Wformat=2                  # Strict format string checking
            #-Wconversion                # Warn about implicit conversions
            #-Wdouble-promotion          # Warn about float to double promotion
            #-Wswitch-enum               # Warn about missing enum cases in switch
            # The following warnings are temporarily disabled due to known issues in QGC codebase
            # that need to be addressed
            -Wno-switch
            # Qt-specific warnings to disable
            -Wno-unknown-warning-option # Don't error on unknown warning options
        )
        qgc_add_optional_no_warning(${target} PRIVATE deprecated-enum-enum-conversion)

    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(
            ${target} PRIVATE
            -Wall # Enable common warnings
            -Wextra # Enable extra warnings
            -Wshadow # Warn about variable shadowing
            #-Wnon-virtual-dtor          # Warn about non-virtual destructors
            #-Wold-style-cast            # Warn about C-style casts
            #-Wcast-align                # Warn about pointer cast alignment
            #-Wunused                    # Warn about unused entities
            #-Woverloaded-virtual        # Warn about overloaded virtual functions
            #-Wsign-conversion           # Warn about sign conversions
            #-Wmisleading-indentation    # Warn about misleading indentation
            #-Wduplicated-cond           # Warn about duplicated conditions
            #-Wduplicated-branches       # Warn about duplicated branches
            #-Wlogical-op                # Warn about logical operations
            #-Wnull-dereference          # Warn about null pointer dereferences
            #-Wuseless-cast              # Warn about useless casts
            #-Wformat=2                  # Strict format string checking
            #-Wdouble-promotion          # Warn about float to double promotion
            #-Wconversion                # Warn about implicit conversions
            #-Wswitch-enum               # Warn about missing enum cases in switch
        )

    elseif(MSVC)
        target_compile_options(
            ${target} PRIVATE
            /W2 # Warning level 2 (ultimate target is level 3)
            # The following warnings are temporarily disabled due to known issues in QGC codebase
            # that need to be addressed
            /wd4996 # deprecated functions (strncpy, etc)
            /wd4389 # signed/unsigned mismatch
            /wd4068 # unknown pragma (for clang pragmas)
            /wd4127 # conditional expression is constant (Qt macros)
            /wd4251 # needs to have dll-interface (Qt classes)
            /wd4275 # non dll-interface class used as base (Qt classes)
            /wd4819 # character encoding issues (non-issue for UTF-8)
        )
    endif()
endfunction()

# ----------------------------------------------------------------------------
# Lenient Warning Settings for Third-Party Dependencies (CPM packages)
#
# Use this function to suppress warnings for compiled (STATIC/SHARED) third-party
# library targets. Call it after CPMAddPackage() with the target name.
#
# DO NOT use this for header-only (INTERFACE) libraries. Because INTERFACE compile
# options propagate to all consuming targets, calling this on an INTERFACE library
# would silently suppress ALL warnings in QGC's own source code.
#
# For header-only dependencies, use SYSTEM include directories instead:
#   target_include_directories(${CMAKE_PROJECT_NAME} SYSTEM PRIVATE ${dep_SOURCE_DIR}/include)
# This tells the compiler to treat those headers as system headers, suppressing
# warnings within them without affecting QGC source code.
# ----------------------------------------------------------------------------
function(qgc_disable_dependency_warnings target)
    if(NOT TARGET "${target}")
        message(WARNING "QGC: qgc_disable_dependency_warnings: Target '${target}' does not exist")
        return()
    endif()

    get_target_property(_target_type ${target} TYPE)
    if(_target_type STREQUAL "INTERFACE_LIBRARY")
        message(
            WARNING "QGC: qgc_disable_dependency_warnings: Target '${target}' is an INTERFACE library. "
                    "Warning flags would propagate to all consumers. Use SYSTEM include directories instead."
        )
        return()
    endif()

    set(_scope PRIVATE)

    set_target_properties(
        ${target}
        PROPERTIES
            COMPILE_WARNING_AS_ERROR OFF
            QGC_DEPENDENCY_TARGET TRUE
            SYSTEM TRUE
    )

    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(
            ${target} ${_scope}
            -w # Suppress all warnings
            -Wno-error # Don't treat warnings as errors
            -Wno-unknown-warning-option # Don't warn about unknown warning options
        )

    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(
            ${target} ${_scope}
            -w # Suppress all warnings
            -Wno-error # Don't treat warnings as errors
        )

    elseif(MSVC)
        target_compile_options(
            ${target} ${_scope}
            /W0 # Disable all warnings
            /WX- # Don't treat warnings as errors
        )
    endif()
endfunction()

# Applies QGC warning, autogen dependency, coverage, sanitizer, unity and precompiled QML header policy to a project
# target, once.
function(qgc_configure_target target)
    if(NOT TARGET "${target}")
        message(FATAL_ERROR "QGC: qgc_configure_target: Target '${target}' does not exist")
    endif()

    get_target_property(_imported ${target} IMPORTED)
    get_target_property(_target_type ${target} TYPE)
    if(_imported
       OR _target_type STREQUAL "INTERFACE_LIBRARY"
       OR _target_type STREQUAL "UTILITY"
    )
        message(FATAL_ERROR "QGC: qgc_configure_target: '${target}' must be a non-imported compiled target")
    endif()

    get_target_property(_configured ${target} QGC_PROJECT_TARGET_CONFIGURED)
    if(_configured)
        return()
    endif()

    qgc_set_warning_flags(${target})
    get_target_property(_automoc ${target} AUTOMOC)
    if(_automoc
       AND NOT "${target}" STREQUAL "${CMAKE_PROJECT_NAME}"
       AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"
    )
        # Generated moc parameters can shadow members; stable APIs may retain unused parameters.
        target_compile_options(
            ${target} PRIVATE
            -Wno-error=shadow
            -Wno-error=unused-parameter
        )
    endif()
    if(_automoc AND QGC_AUTOGEN_TARGET_DEPENDS)
        # moc reads sources and generated headers, never built libraries. Forwarding the target's own dependencies
        # makes its autogen step wait for every archive it links, which builds the libraries one after another.
        set_property(TARGET ${target} PROPERTY AUTOGEN_ORIGIN_DEPENDS OFF)
        set_property(
            TARGET ${target}
            APPEND
            PROPERTY AUTOGEN_TARGET_DEPENDS ${QGC_AUTOGEN_TARGET_DEPENDS}
        )
    endif()
    if(COMMAND qgc_apply_coverage_to_target)
        qgc_apply_coverage_to_target(${target})
    endif()
    if(COMMAND qgc_apply_sanitizers_to_target)
        qgc_apply_sanitizers_to_target(${target})
    endif()
    if(QGC_UNITY_BUILD)
        _qgc_apply_unity_build(${target})
    endif()
    _qgc_reuse_qml_pch(${target})
    set_target_properties(
        ${target}
        PROPERTIES
            QGC_PROJECT_TARGET_CONFIGURED TRUE
    )
endfunction()

# Unity builds cover QGC targets only: bundled third-party sources are not unity-safe. A target
# that sets UNITY_BUILD itself keeps its choice.
function(_qgc_apply_unity_build target)
    get_target_property(_unity_build ${target} UNITY_BUILD)
    if(NOT _unity_build MATCHES "-NOTFOUND$")
        return()
    endif()
    set_target_properties(
        ${target}
        PROPERTIES
            UNITY_BUILD ON
            UNITY_BUILD_BATCH_SIZE 16
    )

    # The moc and QML type registration units already aggregate the whole target; batching them
    # with sources creates one oversized unit that finishes last.
    get_target_property(_binary_dir ${target} BINARY_DIR)
    get_target_property(_autogen_dir ${target} AUTOGEN_BUILD_DIR)
    if(NOT _autogen_dir)
        set(_autogen_dir "${_binary_dir}/${target}_autogen")
    endif()
    string(TOLOWER "${target}_qmltyperegistrations.cpp" _registrations)
    set(_aggregates "${_autogen_dir}/mocs_compilation.cpp" "${_binary_dir}/${_registrations}")
    foreach(_config IN LISTS CMAKE_CONFIGURATION_TYPES)
        list(APPEND _aggregates "${_autogen_dir}/mocs_compilation_${_config}.cpp")
    endforeach()
    set_source_files_properties(
        ${_aggregates}
        TARGET_DIRECTORY
        ${target}
        PROPERTIES
            SKIP_UNITY_BUILD_INCLUSION ON
    )
endfunction()

# Every file qmlcachegen generates includes qqmlprivate.h, which costs more to parse than the file itself. Clang builds
# compile it once and share it between the QML modules. Clang accepts a precompiled header whose definitions are a subset
# of the target's, so QGCQmlPch links Qt6::Qml alone. Not for GCC and MSVC: ccache reads their much larger headers
# (about 200 MB) for every file, which slows cached builds, and nearly all CI builds are cached.
function(_qgc_reuse_qml_pch target)
    get_target_property(_target_type ${target} TYPE)
    get_target_property(_qml_uri ${target} QT_QML_MODULE_URI)
    get_target_property(_own_pch ${target} PRECOMPILE_HEADERS)
    if(NOT _target_type STREQUAL "STATIC_LIBRARY"
       OR NOT _qml_uri
       OR _own_pch
       OR QT_QML_NO_CACHEGEN
       OR CMAKE_DISABLE_PRECOMPILE_HEADERS
       OR NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang"
       OR MSVC
       OR NOT CMAKE_GENERATOR STREQUAL "Ninja"
    )
        return()
    endif()

    if(NOT TARGET QGCQmlPch)
        set(_source "${CMAKE_BINARY_DIR}/QGCQmlPch.cpp")
        if(NOT EXISTS "${_source}")
            file(WRITE "${_source}" "")
        endif()
        add_library(QGCQmlPch STATIC "${_source}")
        set_target_properties(
            QGCQmlPch
            PROPERTIES
                EXCLUDE_FROM_ALL ON
                AUTOMOC OFF
                AUTORCC OFF
                AUTOUIC OFF
        )
        target_link_libraries(QGCQmlPch PRIVATE Qt6::Qml)
        target_precompile_headers(QGCQmlPch PRIVATE <QtQml/qqmlprivate.h>)
        qgc_configure_target(QGCQmlPch)
    endif()
    target_precompile_headers(${target} REUSE_FROM QGCQmlPch)
endfunction()

# Recurses through project subdirectories under root_directory, configuring their compiled targets.
function(_qgc_configure_directory_targets directory root_directory)
    get_property(
        _targets
        DIRECTORY "${directory}"
        PROPERTY BUILDSYSTEM_TARGETS
    )
    foreach(_target IN LISTS _targets)
        get_target_property(_dependency_target ${_target} QGC_DEPENDENCY_TARGET)
        get_target_property(_target_type ${_target} TYPE)
        if(NOT _dependency_target AND _target_type MATCHES "^(EXECUTABLE|STATIC_LIBRARY|SHARED_LIBRARY|MODULE_LIBRARY|OBJECT_LIBRARY)$")
            qgc_configure_target(${_target})
        endif()
    endforeach()

    get_property(
        _subdirectories
        DIRECTORY "${directory}"
        PROPERTY SUBDIRECTORIES
    )
    foreach(_subdirectory IN LISTS _subdirectories)
        get_property(
            _source_directory
            DIRECTORY "${_subdirectory}"
            PROPERTY SOURCE_DIR
        )
        cmake_path(IS_PREFIX root_directory "${_source_directory}" NORMALIZE _is_project_directory)
        if(_is_project_directory)
            _qgc_configure_directory_targets("${_subdirectory}" "${root_directory}")
        endif()
    endforeach()
endfunction()

# External source trees and targets marked as dependencies are excluded.
function(qgc_configure_directory_targets directory)
    if(NOT IS_ABSOLUTE "${directory}" OR NOT IS_DIRECTORY "${directory}")
        message(FATAL_ERROR "QGC: qgc_configure_directory_targets: '${directory}' must be an absolute source directory")
    endif()

    get_property(
        _source_directory
        DIRECTORY "${directory}"
        PROPERTY SOURCE_DIR
    )
    if(NOT _source_directory)
        message(FATAL_ERROR "QGC: qgc_configure_directory_targets: '${directory}' has not been added to the build")
    endif()
    _qgc_configure_directory_targets("${directory}" "${_source_directory}")
endfunction()

# ----------------------------------------------------------------------------
# Apply warning flags to QGC main target
# Called from main CMakeLists.txt after target is created
# ----------------------------------------------------------------------------
function(qgc_apply_warning_flags)
    if(QGC_ENABLE_WERROR)
        message(STATUS "QGC: Enabling warnings as errors for main source code")
    else()
        message(STATUS "QGC: Compiler warnings enabled without warnings-as-errors")
    endif()
    qgc_configure_target(${CMAKE_PROJECT_NAME})
endfunction()
