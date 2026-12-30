# ----------------------------------------------------------------------------
# QGroundControl CMake Helper Functions
# ----------------------------------------------------------------------------

include_guard(GLOBAL)

# ----------------------------------------------------------------------------
# qgc_set_qt_resource_alias
# Sets Qt resource aliases for files based on their filenames
# Args: List of resource files
# ----------------------------------------------------------------------------
function(qgc_set_qt_resource_alias)
    foreach(resource_file IN LISTS ARGN)
        if(NOT EXISTS "${resource_file}")
            message(WARNING "QGC: Resource file does not exist: ${resource_file}")
            continue()
        endif()
        get_filename_component(alias "${resource_file}" NAME)
        set_source_files_properties(
            "${resource_file}"
            PROPERTIES
                QT_RESOURCE_ALIAS "${alias}"
        )
    endforeach()
endfunction()

# ----------------------------------------------------------------------------
# _qgc_write_if_changed
# Writes a generated build-dir file only when its content differs, so the mtime
# stays stable across reconfigures. AUTOMOC re-runs moc for every target when
# its executable (the moccache launcher) is newer than the generated files.
# End lines with \n: on Windows file(WRITE) adds the \r, and file(READ) removes it.
# ----------------------------------------------------------------------------
function(_qgc_write_if_changed path content)
    if(EXISTS "${path}")
        file(READ "${path}" _existing)
        if(_existing STREQUAL content)
            return()
        endif()
    endif()
    file(WRITE "${path}" "${content}")
endfunction()

# ----------------------------------------------------------------------------
# qgc_link_compile_commands
# Links compile_commands.json into the source directory, where clangd looks for it. The default preset's build always
# takes the link; another build only when there is none, or its build directory is gone.
# ----------------------------------------------------------------------------
function(qgc_link_compile_commands)
    set(_link "${CMAKE_SOURCE_DIR}/compile_commands.json")
    # In-source builds make link and target the same path, which CREATE_LINK rejects.
    if(CMAKE_HOST_WIN32 OR CMAKE_BINARY_DIR STREQUAL CMAKE_SOURCE_DIR)
        return()
    endif()
    if(CMAKE_BINARY_DIR STREQUAL "${CMAKE_SOURCE_DIR}/build" OR NOT EXISTS "${_link}")
        file(CREATE_LINK "${CMAKE_BINARY_DIR}/compile_commands.json" "${_link}" SYMBOLIC)
    endif()
endfunction()

# ----------------------------------------------------------------------------
# qgc_get_directories
# Sets out_var to directory and all those added below it so far, parents first. External source trees are included.
# ----------------------------------------------------------------------------
function(qgc_get_directories out_var directory)
    set(_directories "${directory}")
    get_property(
        _subdirectories
        DIRECTORY "${directory}"
        PROPERTY SUBDIRECTORIES
    )
    foreach(_subdirectory IN LISTS _subdirectories)
        qgc_get_directories(_below "${_subdirectory}")
        list(APPEND _directories ${_below})
    endforeach()
    set(${out_var}
        "${_directories}"
        PARENT_SCOPE
    )
endfunction()

# ----------------------------------------------------------------------------
# qgc_get_targets
# Sets out_var to the targets that the given directories themselves define.
# ----------------------------------------------------------------------------
function(qgc_get_targets out_var)
    set(_targets "")
    foreach(_directory IN LISTS ARGN)
        get_property(
            _directory_targets
            DIRECTORY "${_directory}"
            PROPERTY BUILDSYSTEM_TARGETS
        )
        list(APPEND _targets ${_directory_targets})
    endforeach()
    set(${out_var}
        "${_targets}"
        PARENT_SCOPE
    )
endfunction()

# Keep AUTOMOC in charge of discovery and QML metadata, but compile its large include list in parallel.
# Single-config Ninja exposes mocs_compilation.cpp as a build-time dependency at this path.
function(qgc_optimize_autogen_sources target)
    if(NOT CMAKE_GENERATOR STREQUAL "Ninja")
        return()
    endif()
    set(_dir "${CMAKE_CURRENT_BINARY_DIR}/${target}_autogen")
    set(_aggregate "${_dir}/mocs_compilation.cpp")
    set(_script "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/modules/GroupMocSources.cmake")
    if("${target}" STREQUAL "QGCCore")
        # Reserve group zero for the generated MAVLink enums.
        set(_first_group 0)
        set(_group_count 8)
    else()
        # Test classes compile faster and need fewer groups to keep the compiler busy.
        set(_first_group 1)
        set(_group_count 4)
    endif()
    set(_outputs)
    foreach(_index RANGE ${_first_group} ${_group_count} 1)
        list(APPEND _outputs "${_dir}/mocs_compilation_${_index}.cpp")
    endforeach()
    add_custom_command(
        OUTPUT ${_outputs}
        COMMAND "${CMAKE_COMMAND}" "-DAUTOGEN_DIR=${_dir}" "-DFIRST_GROUP=${_first_group}" "-DGROUP_COUNT=${_group_count}" -P "${_script}"
        DEPENDS "${_aggregate}" "${_script}" "${CMAKE_CURRENT_FUNCTION_LIST_FILE}"
        COMMENT "Grouping moc sources for ${target}"
        VERBATIM
    )
    set_property(SOURCE "${_aggregate}" PROPERTY HEADER_FILE_ONLY ON)

    set_source_files_properties(
        ${_outputs}
        PROPERTIES
            SKIP_AUTOGEN ON
            SKIP_UNITY_BUILD_INCLUSION ON
    )
    target_sources(
        ${target}
        PRIVATE
            ${_outputs}
    )
endfunction()

# Qt generates this unit from the core's moc metadata. Compile it once for both executables,
# outside the archive where the linker could discard its unreferenced registration constructor.
function(qgc_attach_qml_registration target startup)
    string(TOLOWER "${target}_qmltyperegistrations.cpp" _name)
    set(_registration "${CMAKE_CURRENT_BINARY_DIR}/${_name}")
    get_target_property(_sources ${target} SOURCES)
    if(NOT _registration IN_LIST _sources)
        message(FATAL_ERROR "Missing QML registration source for ${target}")
    endif()
    list(REMOVE_ITEM _sources "${_registration}")
    set_property(TARGET ${target} PROPERTY SOURCES "${_sources}")
    if(CMAKE_GENERATOR STREQUAL "Ninja")
        # qmltyperegistrar rewrites its output even when no exported type changed. Keep Qt's /bigobj flag.
        set(_stable "${CMAKE_CURRENT_BINARY_DIR}/stable_${_name}")
        add_custom_command(
            OUTPUT "${_stable}"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_registration}" "${_stable}"
            DEPENDS "${_registration}"
            COMMENT "Checking QML type registrations for ${target}"
            VERBATIM
        )
        get_property(
            _options
            SOURCE "${_registration}"
            PROPERTY COMPILE_OPTIONS
        )
        set_property(SOURCE "${_stable}" PROPERTY COMPILE_OPTIONS "${_options}")
        set(_registration "${_stable}")
    endif()
    set_source_files_properties(
        "${_registration}"
        PROPERTIES
            SKIP_AUTOGEN ON
            SKIP_UNITY_BUILD_INCLUSION ON
    )
    target_sources(
        ${startup}
        PRIVATE
            "${_registration}"
    )
endfunction()

# Link both programs to the same startup objects and preserve the core's self-registering plugin factories.
function(qgc_link_core target)
    # Qt scans an executable's QML imports, for the plugins to link and to deploy, only if it links Qt6::Qml itself.
    target_link_libraries(
        ${target}
        PRIVATE
            QGCAppStartup
            QGCCore
            Qt6::Qml
    )
    # Not $<LINK_LIBRARY:...>, which hides the core when Qt walks the linked targets for the plugins to link or deploy.
    set_property(TARGET ${target} PROPERTY LINK_LIBRARY_OVERRIDE "WHOLE_ARCHIVE,QGCCore")
    set_property(TARGET ${target} PROPERTY QT_QML_IMPORT_SCANNER_EXTRA_ROOT_PATHS "${CMAKE_SOURCE_DIR}/src")
    # Its moc reads the same generated protocol headers as the core's.
    set_property(
        TARGET ${target}
        APPEND
        PROPERTY AUTOGEN_TARGET_DEPENDS qgc-analysis-headers
    )
endfunction()

# ----------------------------------------------------------------------------
# qgc_add_big_resources
# Embeds large files with rcc's two-pass mode: rcc writes the payload straight
# into a compiled object instead of the compiler parsing a multi-megabyte byte
# array. Arguments after the resource name are forwarded to qt_add_resources().
# ----------------------------------------------------------------------------
function(qgc_add_big_resources target resource_name)
    qt_add_resources(${target} ${resource_name} BIG_RESOURCES ${ARGN})

    # Qt falls back to ordinary resources where two-pass mode is unsupported (Xcode for iOS).
    set(_object_library ${target}_${resource_name}_obj)
    if(NOT TARGET ${_object_library})
        return()
    endif()

    # For resources declared in a subdirectory Qt creates a pass-1 target. Without this edge Xcode
    # also assigns its generation rule to the object library, producing two rules for the same file.
    if(TARGET ${target}_${resource_name})
        add_dependencies(${_object_library} ${target}_${resource_name})
    endif()

    # rcc patches the payload into the pass-1 object; LTO objects hold compiler IR instead of that placeholder.
    set(_properties INTERPROCEDURAL_OPTIMIZATION)
    foreach(_config IN LISTS CMAKE_CONFIGURATION_TYPES CMAKE_BUILD_TYPE)
        string(TOUPPER "${_config}" _config)
        list(APPEND _properties INTERPROCEDURAL_OPTIMIZATION_${_config})
    endforeach()
    foreach(_property IN LISTS _properties)
        set_property(TARGET ${_object_library} PROPERTY ${_property} OFF)
    endforeach()
    set_property(TARGET ${_object_library} PROPERTY UNITY_BUILD OFF)

    # Only targets in this directory see the rule for the patched object; Qt adds that link for static libraries.
    get_target_property(_target_type ${target} TYPE)
    get_target_property(_target_directory ${target} SOURCE_DIR)
    if(_target_type STREQUAL "OBJECT_LIBRARY")
        # TARGET_OBJECTS omits the precompiled object patched by rcc's second pass.
        target_sources(
            ${target}
            INTERFACE
                "${CMAKE_CURRENT_BINARY_DIR}/.qt/rcc/qrc_${resource_name}${CMAKE_CXX_OUTPUT_EXTENSION}"
        )
    endif()
    if(NOT _target_type STREQUAL "STATIC_LIBRARY" AND NOT _target_directory STREQUAL CMAKE_CURRENT_SOURCE_DIR)
        add_custom_target(
            ${target}_${resource_name}_pass2
            DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/.qt/rcc/qrc_${resource_name}${CMAKE_CXX_OUTPUT_EXTENSION}"
            COMMENT "Embedding resource ${resource_name}"
        )
        add_dependencies(${target} ${target}_${resource_name}_pass2)
    endif()
endfunction()

# ----------------------------------------------------------------------------
# qgc_set_linker
# Attempts to use a faster linker (mold, lld, or gold) if available
# Falls back to the system default linker
# ----------------------------------------------------------------------------
function(qgc_set_linker)
    # Cross-compile toolchains supply their own linker. NDK + LTO + mold is broken (NDK ships no LLVMgold.so).
    if(CMAKE_CROSSCOMPILING)
        return()
    endif()

    include(CheckLinkerFlag)
    include(CMakePushCheckState)

    cmake_push_check_state(RESET)

    foreach(_ld mold lld gold)
        set(_flag "-fuse-ld=${_ld}")
        check_linker_flag(CXX "${_flag}" HAVE_LD_${_ld})

        if(HAVE_LD_${_ld})
            cmake_pop_check_state()
            add_link_options("${_flag}")
            set(QGC_LINKER
                "${_ld}"
                PARENT_SCOPE
            )
            message(STATUS "QGC: Using ${_ld} linker")
            return()
        endif()
    endforeach()

    cmake_pop_check_state()

    message(STATUS "QGC: No alternative linker (mold/lld/gold) found - using system default")
endfunction()

# ----------------------------------------------------------------------------
# qgc_set_msvc_linker
# Links MSVC builds with lld-link when QGC_USE_LLD_LINK is ON (CMake 3.29+ LINKER_TYPE).
# lld-link cannot link /GL objects, so IPO (Release) builds keep link.exe.
# ----------------------------------------------------------------------------
function(qgc_set_msvc_linker)
    if(NOT QGC_USE_LLD_LINK OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        return()
    endif()
    if(CMAKE_VERSION VERSION_LESS 3.29)
        message(STATUS "QGC: QGC_USE_LLD_LINK needs CMake 3.29 or newer - using link.exe")
        return()
    endif()
    if(CMAKE_INTERPROCEDURAL_OPTIMIZATION OR CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE)
        message(STATUS "QGC: lld-link cannot link IPO (/GL) objects - using link.exe")
        return()
    endif()
    # Use CMake's own lld-link lookup (made at the first configure) so try_compile checks link with the same tool.
    if(NOT IS_ABSOLUTE "${CMAKE_LINKER_LLD}" OR NOT EXISTS "${CMAKE_LINKER_LLD}")
        message(STATUS "QGC: lld-link not found on PATH or in CMAKE_LINKER_LLD - using link.exe")
        return()
    endif()

    set(CMAKE_LINKER_TYPE
        LLD
        PARENT_SCOPE
    )
    set(QGC_LINKER
        lld-link
        PARENT_SCOPE
    )
    message(STATUS "QGC: Using lld-link (${CMAKE_LINKER_LLD})")
endfunction()

# ----------------------------------------------------------------------------
# qgc_set_msvc_runtime
# Selects the DLL C++ runtime of MSVC builds. With QGC_USE_RELEASE_QT a Debug build takes the release runtime and the
# release Qt together, because the two runtimes cannot be mixed. Call before the first find_package(): imported
# targets copy the configuration mapping when they are created.
# ----------------------------------------------------------------------------
function(qgc_set_msvc_runtime)
    if(NOT QGC_USE_RELEASE_QT)
        set(CMAKE_MSVC_RUNTIME_LIBRARY
            "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL"
            PARENT_SCOPE
        )
        return()
    endif()
    set(CMAKE_MSVC_RUNTIME_LIBRARY
        "MultiThreadedDLL"
        PARENT_SCOPE
    )
    # The empty last entry keeps imported targets without configurations usable.
    set(CMAKE_MAP_IMPORTED_CONFIG_DEBUG
        "RelWithDebInfo;Release;"
        PARENT_SCOPE
    )
    message(STATUS "QGC: Debug builds link the release Qt and C++ runtime")
endfunction()

# ----------------------------------------------------------------------------
# qgc_config_clang_tidy
# Runs clang-tidy with every C++ compile when QGC_ENABLE_CLANG_TIDY is on
# ----------------------------------------------------------------------------
function(qgc_config_clang_tidy)
    if(NOT QGC_ENABLE_CLANG_TIDY)
        return()
    endif()
    find_program(QGC_CLANG_TIDY_PROGRAM NAMES clang-tidy)
    if(QGC_CLANG_TIDY_PROGRAM)
        # Not cached: clang-tidy would keep running after the option is turned off.
        set(CMAKE_CXX_CLANG_TIDY
            "${QGC_CLANG_TIDY_PROGRAM}"
            PARENT_SCOPE
        )
        message(STATUS "QGC: clang-tidy enabled (${QGC_CLANG_TIDY_PROGRAM})")
    else()
        message(WARNING "QGC: QGC_ENABLE_CLANG_TIDY is ON but clang-tidy not found")
    endif()
endfunction()

# ----------------------------------------------------------------------------
# qgc_set_memcheck_options
# Sets how `ctest -T memcheck` (the check-memcheck targets) runs Valgrind. Call it before include(CTest), which writes
# the options to DartConfiguration.tcl. CTest splits them at spaces: a list would reach Valgrind as one argument.
# ----------------------------------------------------------------------------
function(qgc_set_memcheck_options)
    if(NOT MEMORYCHECK_COMMAND_OPTIONS)
        string(
            CONCAT _options "--tool=memcheck --leak-check=full --show-leak-kinds=definite,possible --track-origins=yes "
                   "--trace-children=yes --error-exitcode=1 --gen-suppressions=all --num-callers=50"
        )
        set(MEMORYCHECK_COMMAND_OPTIONS
            "${_options}"
            PARENT_SCOPE
        )
    endif()
    set(MEMORYCHECK_SUPPRESSIONS_FILE
        "${CMAKE_SOURCE_DIR}/tools/debuggers/valgrind.supp"
        PARENT_SCOPE
    )
endfunction()

# ----------------------------------------------------------------------------
# qgc_enable_pie
# Enables Position Independent Executables (PIE) for improved security
# Note: MSVC/Windows uses ASLR instead of PIE (enabled by default)
# ----------------------------------------------------------------------------
function(qgc_enable_pie)
    if(MSVC)
        return()
    endif()

    include(CheckPIESupported)
    check_pie_supported(OUTPUT_VARIABLE _output LANGUAGES C CXX)

    if(CMAKE_C_LINK_PIE_SUPPORTED AND CMAKE_CXX_LINK_PIE_SUPPORTED)
        set(CMAKE_POSITION_INDEPENDENT_CODE
            ON
            PARENT_SCOPE
        )
        message(STATUS "QGC: PIE enabled")
    else()
        message(WARNING "QGC: PIE not supported - ${_output}")
    endif()
endfunction()

# ----------------------------------------------------------------------------
# qgc_enable_split_dwarf
# Enables -gsplit-dwarf + --gdb-index for the current build.
#
# Split-DWARF emits debug info into sidecar .dwo files instead of embedding
# it in .o; the linker then never reads/relocates DWARF, cutting Debug link
# time by 40-60% on QGC-sized projects. gdb follows the .dwo sidecars
# transparently at debug time.
#
# Only applies on ELF targets (Linux, Android). macOS uses dSYM bundles and
# Windows MSVC uses PDBs — both already separate debug info, so split-DWARF
# is a no-op or actively harmful there. Skipped under IPO/LTO because LTO
# rewrites debug info at link time and defeats the split.
#
# --gdb-index requires gold, lld, or mold; qgc_set_linker() prefers those.
# ----------------------------------------------------------------------------
function(qgc_enable_split_dwarf)
    if(NOT QGC_SPLIT_DWARF)
        return()
    endif()
    if(APPLE
       OR MSVC
       OR NOT (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    )
        return()
    endif()
    if(CMAKE_INTERPROCEDURAL_OPTIMIZATION)
        message(STATUS "QGC: split-DWARF disabled (IPO/LTO active)")
        return()
    endif()

    # Per-config so Release (no debug info) is untouched.
    add_compile_options($<$<CONFIG:Debug,RelWithDebInfo>:-gsplit-dwarf>)

    # --gdb-index is a linker feature; only emit when the selected linker
    # supports it. mold/lld/gold do; bfd (system default on older distros)
    # does not. qgc_set_linker() exports QGC_LINKER when it picks one.
    if(QGC_LINKER MATCHES "^(mold|lld|gold)$")
        add_link_options($<$<CONFIG:Debug,RelWithDebInfo>:LINKER:--gdb-index>)
        set(_gdb_index ON)
    else()
        set(_gdb_index OFF)
        message(STATUS "QGC: --gdb-index skipped (needs mold/lld/gold; have '${QGC_LINKER}')")
    endif()

    set(QGC_SPLIT_DWARF_ACTIVE
        ON
        PARENT_SCOPE
    )
    set(QGC_SPLIT_DWARF_GDB_INDEX
        ${_gdb_index}
        PARENT_SCOPE
    )
    message(STATUS "QGC: split-DWARF enabled (-gsplit-dwarf, gdb-index=${_gdb_index})")
endfunction()

# ----------------------------------------------------------------------------
# qgc_enable_ipo
# Enables Interprocedural Optimization (IPO/LTO) for Release builds
# ----------------------------------------------------------------------------
function(qgc_enable_ipo)
    if(LINUX)
        return()
    endif()

    if(CMAKE_CONFIGURATION_TYPES OR CMAKE_BUILD_TYPE STREQUAL "Release")
        include(CheckIPOSupported)
        check_ipo_supported(
            RESULT _result
            OUTPUT _output
            LANGUAGES C CXX
        )

        if(_result)
            set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE
                TRUE
                PARENT_SCOPE
            )
            message(STATUS "QGC: IPO/LTO enabled for Release build")
        else()
            message(WARNING "QGC: IPO/LTO not supported - ${_output}")
        endif()
    else()
        message(STATUS "QGC: IPO/LTO disabled for ${CMAKE_BUILD_TYPE} build")
    endif()
endfunction()

# ----------------------------------------------------------------------------
# qgc_enable_lto_cache
# Lets Apple's and Android's linkers reuse the code they generated for modules
# that did not change since an earlier IPO link. The output is identical to an
# uncached link's. The linker itself removes entries unused for a week.
# ----------------------------------------------------------------------------
function(qgc_enable_lto_cache)
    if(APPLE)
        set(_option "-cache_path_lto,")
    elseif(ANDROID)
        set(_option "--thinlto-cache-dir=")
    else()
        return()
    endif()
    if(NOT CMAKE_INTERPROCEDURAL_OPTIMIZATION_RELEASE)
        return()
    endif()

    set(QGC_LTO_CACHE_DIR
        "${CMAKE_BINARY_DIR}/lto-cache"
        CACHE PATH "Directory for the linker's ThinLTO cache (Apple and Android)"
    )
    # Apple's linker creates only the last directory of the path.
    file(MAKE_DIRECTORY "${QGC_LTO_CACHE_DIR}")
    add_link_options("$<$<CONFIG:Release>:LINKER:${_option}${QGC_LTO_CACHE_DIR}>")
    message(STATUS "QGC: ThinLTO cache: ${QGC_LTO_CACHE_DIR}")
endfunction()

# ----------------------------------------------------------------------------
# qgc_require_cpm_added
# Fails configuration if a required CPM package was not added
# Args: package_name - the CPMAddPackage NAME (checks <package_name>_ADDED)
# ----------------------------------------------------------------------------
function(qgc_require_cpm_added package_name)
    if(NOT ARGC EQUAL 1 OR NOT package_name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
        message(FATAL_ERROR "qgc_require_cpm_added: exactly one valid CPM package name is required")
    endif()

    set(_added_variable "${package_name}_ADDED")
    if(NOT DEFINED ${_added_variable} OR NOT "${${_added_variable}}")
        message(
            FATAL_ERROR "QGC: ${package_name} (required dependency) was not added by CPM. " "This package must be vendored from source; if QGC_USE_SYSTEM_LIBS or "
                        "QGC_SYSTEM_LIBS_ONLY resolved it via find_package(), configure without them."
        )
    endif()
endfunction()

# ----------------------------------------------------------------------------
# qgc_install_license
# Ships the licence files of a library linked into the application where its packages carry GStreamer's notice:
# share/licenses/<name> of the install tree (AppImage, .deb, .rpm, Windows installer), the macOS bundle's
# Contents/Resources/licenses/<name>, the iOS bundle's licenses/<name>, and the APK's assets/licenses/<name>, staged
# in QGC_ANDROID_EXTRA_ASSETS_DIR now
# Args: name - the library's directory under licenses/; files... - its licence files
# ----------------------------------------------------------------------------
function(qgc_install_license name)
    if(NOT name MATCHES "^[A-Za-z0-9_.+-]+$" OR ARGC LESS 2)
        message(FATAL_ERROR "qgc_install_license: a library name and at least one licence file are required")
    endif()
    foreach(_file IN LISTS ARGN)
        if(NOT EXISTS "${_file}")
            message(FATAL_ERROR "qgc_install_license(${name}): ${_file} does not exist")
        endif()
    endforeach()

    if(ANDROID)
        set(_dir "${QGC_ANDROID_EXTRA_ASSETS_DIR}/licenses/${name}")
        file(REMOVE_RECURSE "${_dir}")
        file(COPY ${ARGN} DESTINATION "${_dir}")
    elseif(IOS)
        target_sources(
            ${CMAKE_PROJECT_NAME}
            PRIVATE
                ${ARGN}
        )
        set_source_files_properties(
            ${ARGN}
            TARGET_DIRECTORY
            ${CMAKE_PROJECT_NAME}
            PROPERTIES
                MACOSX_PACKAGE_LOCATION "licenses/${name}"
                HEADER_FILE_ONLY TRUE
        )
    elseif(MACOS)
        install(
            FILES ${ARGN}
            DESTINATION "${CMAKE_PROJECT_NAME}.app/Contents/Resources/licenses/${name}"
            COMPONENT Runtime
        )
    else()
        # Runtime: the component the .deb, .rpm and Windows packages are made of (cmake/install/CPack)
        install(
            FILES ${ARGN}
            DESTINATION "share/licenses/${name}"
            COMPONENT Runtime
        )
    endif()
endfunction()

# Bundle matching JSON files while keeping paths inside the source directory.
function(qgc_add_json_resources name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "NO_RECURSE" "PREFIX;PATTERN;TARGET" "")
    if(NOT name OR NOT name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
        message(FATAL_ERROR "qgc_add_json_resources: a valid resource name is required")
    endif()
    if(ARG_KEYWORDS_MISSING_VALUES)
        message(FATAL_ERROR "qgc_add_json_resources(${name}): missing values for: ${ARG_KEYWORDS_MISSING_VALUES}")
    endif()
    if(ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "qgc_add_json_resources(${name}): unknown arguments: ${ARG_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT DEFINED ARG_TARGET)
        set(ARG_TARGET QGCCore)
    endif()
    if(NOT TARGET "${ARG_TARGET}")
        message(FATAL_ERROR "qgc_add_json_resources(${name}): target '${ARG_TARGET}' does not exist")
    endif()
    if(NOT ARG_PREFIX)
        set(ARG_PREFIX "/json")
    endif()
    if(NOT ARG_PATTERN)
        set(ARG_PATTERN "*.json")
    endif()
    if(IS_ABSOLUTE "${ARG_PATTERN}" OR ARG_PATTERN MATCHES "(^|[/\\\\])[.][.]([/\\\\]|$)")
        message(FATAL_ERROR "qgc_add_json_resources(${name}): PATTERN must remain under the current source directory")
    endif()
    set(_glob GLOB_RECURSE)
    if(ARG_NO_RECURSE)
        set(_glob GLOB)
    endif()
    # Both permitted file() forms are selected immediately above.
    # cmake-lint: disable=C0114
    file(${_glob} _json CONFIGURE_DEPENDS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/${ARG_PATTERN}")
    if(NOT _json)
        message(FATAL_ERROR "qgc_add_json_resources(${name}): no files matched '${ARG_PATTERN}' in ${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
    qt_add_resources(
        ${ARG_TARGET} ${name}
        PREFIX "${ARG_PREFIX}"
        FILES
            ${_json}
    )
endfunction()
