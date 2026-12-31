include_guard(GLOBAL)

# Split only an oversized group. Each level uses one bit from the next hex digit
# of the filename hash, so adding a file leaves every other group untouched.
function(_qgc_assign_qml_cache_group target prefix)
    list(LENGTH ARGN _count)
    string(LENGTH "${prefix}" _depth)
    if(_count EQUAL 0)
        return()
    endif()
    if(_count LESS_EQUAL 6 OR _depth EQUAL 64)
        set_source_files_properties(
            ${ARGN}
            TARGET_DIRECTORY
            ${target}
            PROPERTIES
                UNITY_GROUP "qmlcache_0${prefix}"
        )
        return()
    endif()

    set(_left "")
    set(_right "")
    foreach(_source IN LISTS ARGN)
        cmake_path(GET _source FILENAME _name)
        string(SHA256 _hash "${_name}")
        string(SUBSTRING "${_hash}" ${_depth} 1 _digit)
        if(_digit MATCHES "[0-7]")
            list(APPEND _left "${_source}")
        else()
            list(APPEND _right "${_source}")
        endif()
    endforeach()
    _qgc_assign_qml_cache_group(${target} "${prefix}0" ${_left})
    _qgc_assign_qml_cache_group(${target} "${prefix}1" ${_right})
endfunction()

# Every file qmlcachegen generates includes qqmlprivate.h, which costs more to parse than the file itself. Compile them in
# groups that parse it once. Small groups: large ones leave too few units to build in parallel, and a changed QML file
# recompiles its whole group. Not a precompiled header: ccache reads all of it (200 MB with GCC or MSVC) for every file.
function(_qgc_group_qml_cache_sources target)
    get_target_property(_unity_build ${target} UNITY_BUILD)
    if(NOT _unity_build MATCHES "-NOTFOUND$")
        return()
    endif()
    get_target_property(_sources ${target} SOURCES)
    set(_cache_sources "${_sources}")
    list(FILTER _cache_sources INCLUDE REGEX "/qmlcache/.+_(qml|js|mjs)\\.cpp$")
    if(NOT _cache_sources)
        return()
    endif()

    _qgc_assign_qml_cache_group(${target} "" ${_cache_sources})

    # Share the Qt headers across the two module-wide files. Qt's per-source big-object option on Windows
    # excludes the registration from unity builds, so leave the loader alone in that case.
    get_target_property(_binary_dir ${target} BINARY_DIR)
    string(TOLOWER "${target}_qmltyperegistrations.cpp" _name)
    set(_registration "${_binary_dir}/${_name}")
    set(_loader "${_binary_dir}/.rcc/qmlcache/${target}_qmlcache_loader.cpp")
    get_source_file_property(_options "${_registration}" TARGET_DIRECTORY ${target} COMPILE_OPTIONS)
    if(_loader IN_LIST _sources
       AND _registration IN_LIST _sources
       AND NOT _options
    )
        set_source_files_properties(
            "${_loader}"
            "${_registration}"
            TARGET_DIRECTORY
            ${target}
            PROPERTIES
                UNITY_GROUP qmlmodule
        )
    endif()

    set_target_properties(
        ${target}
        PROPERTIES
            UNITY_BUILD ON
            UNITY_BUILD_MODE GROUP
            UNITY_BUILD_RELOCATABLE ON
    )
endfunction()
