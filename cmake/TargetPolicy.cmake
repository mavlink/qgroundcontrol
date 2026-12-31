include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/CompilerWarnings.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/UnityBuild.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/QmlCacheGroups.cmake")

# Core modules expose their own headers to other application sources. Wait for Qt to declare the module's
# resource, plugin and registration targets before applying compile policy.
function(qgc_add_module)
    cmake_parse_arguments(PARSE_ARGV 0 ARG "" "" "SOURCES")
    if(ARG_UNPARSED_ARGUMENTS OR ARG_KEYWORDS_MISSING_VALUES)
        message(FATAL_ERROR "qgc_add_module: expected SOURCES followed by source files")
    endif()
    if(ARG_SOURCES)
        target_sources(
            QGCCore
            PRIVATE
                ${ARG_SOURCES}
        )
    endif()
    target_include_directories(QGCCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    cmake_language(DEFER CALL qgc_configure_local_targets)
endfunction()

# Applies QGC warning, Qt definition, autogen dependency, coverage, sanitizer and unity policy to a project target, once.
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
    # Set on each target because most libraries do not link QGCCore. Qt drops the file, line and function of log
    # messages from Release builds unless QT_MESSAGELOGCONTEXT is defined.
    target_compile_definitions(
        ${target}
        PRIVATE
            $<$<CONFIG:Release>:QT_MESSAGELOGCONTEXT>
            $<$<BOOL:${QGC_QT_DISABLE_DEPRECATED_UP_TO}>:QT_DISABLE_DEPRECATED_UP_TO=${QGC_QT_DISABLE_DEPRECATED_UP_TO}>
            $<$<BOOL:${QGC_QT_ENABLE_STRICT_MODE_UP_TO}>:QT_ENABLE_STRICT_MODE_UP_TO=${QGC_QT_ENABLE_STRICT_MODE_UP_TO}>
    )
    get_target_property(_automoc ${target} AUTOMOC)
    if(_automoc
       AND NOT "${target}" STREQUAL "QGCCore"
       AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang"
    )
        # Generated moc parameters can shadow members; stable APIs may retain unused parameters.
        target_compile_options(
            ${target} PRIVATE
            -Wno-error=shadow
            -Wno-error=unused-parameter
        )
    endif()
    # moc reads sources and generated headers, never built libraries. Forwarding the target's own dependencies makes its
    # autogen step wait for every archive it links, which builds the libraries one after another. A target whose moc
    # reads generated headers names their generator in AUTOGEN_TARGET_DEPENDS. A custom build may add generators of its
    # own, so it keeps CMake's dependency graph.
    if(_automoc AND NOT QGC_CUSTOM_BUILD)
        set_property(TARGET ${target} PROPERTY AUTOGEN_ORIGIN_DEPENDS OFF)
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
    _qgc_group_qml_cache_sources(${target})
    set_target_properties(
        ${target}
        PROPERTIES
            QGC_PROJECT_TARGET_CONFIGURED TRUE
    )
endfunction()

# Include Qt targets in one directory (the current directory or a custom overlay), excluding its subdirectories.
function(qgc_configure_local_targets)
    get_property(
        _targets
        DIRECTORY ${ARGN}
        PROPERTY BUILDSYSTEM_TARGETS
    )
    foreach(_target IN LISTS _targets)
        get_target_property(_dependency_target ${_target} QGC_DEPENDENCY_TARGET)
        get_target_property(_target_type ${_target} TYPE)
        if(NOT _dependency_target AND _target_type MATCHES "^(EXECUTABLE|STATIC_LIBRARY|SHARED_LIBRARY|MODULE_LIBRARY|OBJECT_LIBRARY)$")
            qgc_configure_target(${_target})
        endif()
    endforeach()
endfunction()
