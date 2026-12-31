# Launchers that QGC puts in front of the compiler (ccache or sccache), the linker (link report), moc (moccache), and rcc.

include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/Helpers.cmake")

# ----------------------------------------------------------------------------
# Launcher scripts
# A caller collects the body for the host's shell in a variable, then writes it.
# ----------------------------------------------------------------------------

# Appends a line that sets the variable name unless the build environment already has it.
function(_qgc_script_env_default body_var name value)
    if(CMAKE_HOST_WIN32)
        set(_line "if not defined ${name} set \"${name}=${value}\"\n")
    else()
        set(_line "export ${name}=\"\${${name}:-${value}}\"\n")
    endif()
    set(${body_var}
        "${${body_var}}${_line}"
        PARENT_SCOPE
    )
endfunction()

# Appends the environment of a moccache run.
function(_qgc_script_moccache_env body_var)
    set(_body "${${body_var}}")
    _qgc_script_env_default(_body MOCCACHE_DIR "${CMAKE_SOURCE_DIR}/.cache/moccache")
    _qgc_script_env_default(_body MOCCACHE_BASEDIR "${CMAKE_BINARY_DIR}")
    _qgc_script_env_default(_body MOCCACHE_MAX_SIZE 1G)
    set(${body_var}
        "${_body}"
        PARENT_SCOPE
    )
endfunction()

# Appends the last line: command, run with the script's own arguments and exit code.
function(_qgc_script_run body_var command)
    if(CMAKE_HOST_WIN32)
        set(_line "${command} %*\nexit /b %ERRORLEVEL%\n")
    else()
        set(_line "exec ${command} \"$@\"\n")
    endif()
    set(${body_var}
        "${${body_var}}${_line}"
        PARENT_SCOPE
    )
endfunction()

# Writes <build>/<name>, or <name>.cmd on Windows, and returns its path.
function(_qgc_write_script out_var name body)
    if(CMAKE_HOST_WIN32)
        set(_path "${CMAKE_BINARY_DIR}/${name}.cmd")
        _qgc_write_if_changed("${_path}" "@echo off\nsetlocal\n${body}")
    else()
        set(_path "${CMAKE_BINARY_DIR}/${name}")
        _qgc_write_if_changed("${_path}" "#!/bin/sh\n${body}")
        # cmakelang 0.6.13 does not recognize file(CHMOD).
        # cmake-lint: disable=E1126
        file(
            CHMOD
            "${_path}"
            PERMISSIONS
            OWNER_READ
            OWNER_WRITE
            OWNER_EXECUTE
            GROUP_READ
            GROUP_EXECUTE
            WORLD_READ
            WORLD_EXECUTE
        )
    endif()
    set(${out_var}
        "${_path}"
        PARENT_SCOPE
    )
endfunction()

# ----------------------------------------------------------------------------
# qgc_config_caching
# Configures compiler caching using ccache or sccache if available
# ----------------------------------------------------------------------------
function(qgc_config_caching)
    # cmake-lint: disable=R0912,R0915
    # Reject unusable cache executables found on PATH.
    function(_qgc_verify_cache_tool _ok _path)
        execute_process(
            COMMAND "${_path}" --version
            RESULT_VARIABLE _res
            OUTPUT_QUIET ERROR_QUIET
        )
        if(NOT _res EQUAL 0)
            set(${_ok}
                FALSE
                PARENT_SCOPE
            )
        endif()
    endfunction()

    # A rebuilt tools/.venv no longer has the ccache that the cache entry names.
    if(QGC_CACHE_PROGRAM
       AND IS_ABSOLUTE "${QGC_CACHE_PROGRAM}"
       AND NOT EXISTS "${QGC_CACHE_PROGRAM}"
    )
        unset(QGC_CACHE_PROGRAM CACHE)
    endif()
    set(_tools_env "$ENV{QGC_PYTHON_ENV}")
    if(NOT _tools_env)
        set(_tools_env "${CMAKE_SOURCE_DIR}/tools/.venv")
    endif()
    # Allow presets to prefer a specific backend via QGC_CACHE_BACKEND
    foreach(_names IN ITEMS "${QGC_CACHE_BACKEND}" "ccache;sccache")
        if(_names)
            # The pinned ccache that `just deps` puts in the tools environment goes ahead of the host's.
            find_program(
                QGC_CACHE_PROGRAM
                NAMES ${_names}
                PATHS "${_tools_env}"
                PATH_SUFFIXES bin Scripts VALIDATOR _qgc_verify_cache_tool
                NO_DEFAULT_PATH
            )
            find_program(QGC_CACHE_PROGRAM NAMES ${_names} VALIDATOR _qgc_verify_cache_tool)
        endif()
    endforeach()

    if(QGC_CACHE_PROGRAM)
        get_filename_component(_cache_tool "${QGC_CACHE_PROGRAM}" NAME_WE)
        message(STATUS "QGC: Using ${_cache_tool} (${QGC_CACHE_PROGRAM})")
        string(TOLOWER "${_cache_tool}" _cache_tool)

        if(_cache_tool STREQUAL "ccache")
            set(_ccache_conf "${CMAKE_SOURCE_DIR}/tools/configs/ccache.conf")
            if(CMAKE_HOST_WIN32)
                # Batch launchers have cmd.exe's 8191-character limit, below Ninja's native Windows limit.
                set(CMAKE_NINJA_FORCE_RESPONSE_FILE
                    ON
                    PARENT_SCOPE
                )
            endif()
            # The environment wins, so external cache setups (CI, an IDE) can override these at build time.
            set(_script "")
            if(EXISTS "${_ccache_conf}")
                _qgc_script_env_default(_script CCACHE_CONFIGPATH "${_ccache_conf}")
            endif()
            set(_ccache_dir "${QGC_CCACHE_DIR}")
            if(NOT _ccache_dir)
                set(_ccache_dir "${CMAKE_SOURCE_DIR}/.cache/ccache")
            endif()
            _qgc_script_env_default(_script CCACHE_DIR "${_ccache_dir}")
            _qgc_script_env_default(_script CCACHE_BASEDIR "${CMAKE_SOURCE_DIR}")
            if(NOT CMAKE_HOST_WIN32)
                # Delete a header compile's output (the PCH) before regenerating it: ccache otherwise hashes the
                # stale PCH beside the -include'd header as an input, so a regenerated PCH never hits and every
                # object using it misses.
                string(
                    APPEND
                    _script
                    [=[
case " $* " in *" -x c++-header "*|*" -x c-header "*)
    _prev=; for _arg; do [ "$_prev" = -o ] && rm -f "$_arg"; _prev=$_arg; done ;;
esac
]=]
                )
            endif()
            # Clang stores the build directory's path in a PCH, and cannot read it once that directory is gone, so give
            # each build directory its own. Nothing else in the key names it: CCACHE_BASEDIR and -ffile-prefix-map hide it.
            if(CMAKE_HOST_WIN32)
                # The arguments are in a response file, which CMake names after the output: cmake_pch.hxx.pch.rsp.
                # MSVC compiles its PCH to cmake_pch.cxx.obj.
                string(APPEND _script "for %%A in (%*) do for %%B in (\"%%~nA\") do if \"%%~xB\"==\".pch\" set \"CCACHE_NAMESPACE=%CCACHE_NAMESPACE%${CMAKE_BINARY_DIR}\"\n")
            else()
                string(APPEND _script "case \" $* \" in *\" -emit-pch \"*) export CCACHE_NAMESPACE=\"\${CCACHE_NAMESPACE}${CMAKE_BINARY_DIR}\" ;; esac\n")
            endif()
            _qgc_script_run(_script "\"${QGC_CACHE_PROGRAM}\"")
            _qgc_write_script(_cache_launcher ccache-launcher "${_script}")
        elseif(_cache_tool STREQUAL "sccache")
            set(_cache_launcher "${QGC_CACHE_PROGRAM}")
            # sccache keys a GCC precompiled header by its preprocessed text, which omits macro definitions, so a
            # changed header can reuse a stale PCH (mozilla/sccache#2562); it cannot cache MSVC PCH users at all.
            # Configure with -DCMAKE_DISABLE_PRECOMPILE_HEADERS=OFF to keep them anyway.
            if(NOT DEFINED CMAKE_DISABLE_PRECOMPILE_HEADERS)
                set(CMAKE_DISABLE_PRECOMPILE_HEADERS
                    ON
                    PARENT_SCOPE
                )
                message(STATUS "QGC: Precompiled headers disabled for sccache")
            endif()
        else()
            return()
        endif()

        # Not cached: a cached launcher would stay in use after QGC_USE_CACHE is turned off.
        set(CMAKE_C_COMPILER_LAUNCHER
            "${_cache_launcher}"
            PARENT_SCOPE
        )
        set(CMAKE_CXX_COMPILER_LAUNCHER
            "${_cache_launcher}"
            PARENT_SCOPE
        )

        # This runs before project(), so the compiler is only known at generation time. Without the flag, Clang
        # records header mtimes in the PCH and ccache rejects it after a fresh checkout or MAVLink regeneration.
        set(_clang_compile "$<AND:$<COMPILE_LANGUAGE:C,CXX,OBJC,OBJCXX>,$<CXX_COMPILER_ID:AppleClang,Clang>>")
        add_compile_options("$<${_clang_compile}:SHELL:-Xclang -fno-pch-timestamp>")
    else()
        message(WARNING "QGC: No ccache/sccache found - building without a compiler cache")
    endif()
endfunction()

# ----------------------------------------------------------------------------
# qgc_config_link_report
# Routes the links of targets created later through tools/link_launcher.py, which logs them to
# <build>/link-report.jsonl. Leaves a launcher the user chose alone. Must be called after find_package(Python3).
# ----------------------------------------------------------------------------
function(qgc_config_link_report)
    if(NOT CMAKE_GENERATOR MATCHES "Ninja|Makefiles")
        message(WARNING "QGC: QGC_LINK_REPORT needs a Ninja or Makefile generator; ignoring with ${CMAKE_GENERATOR}")
        return()
    endif()
    foreach(_language IN ITEMS C CXX OBJC OBJCXX)
        set(_variable "CMAKE_${_language}_LINKER_LAUNCHER")
        if(NOT ${_variable})
            set(${_variable}
                "${Python3_EXECUTABLE};${CMAKE_SOURCE_DIR}/tools/link_launcher.py;--log;${CMAKE_BINARY_DIR}/link-report.jsonl;--"
                PARENT_SCOPE
            )
        endif()
    endforeach()
endfunction()

# ----------------------------------------------------------------------------
# _qgc_write_moccache_stats_script
# Writes a post-build script that prints moccache hit/miss stats for the
# ninja build currently running (entries newer than the build start derived
# from .ninja_log, from this build dir). It is a no-op unless MOCCACHE_STATS
# is set in the build environment.
# ----------------------------------------------------------------------------
function(_qgc_write_moccache_stats_script python launcher_py out_var)
    if(CMAKE_HOST_WIN32)
        set(_script "if not defined MOCCACHE_STATS exit /b 0\n")
        set(_ignore_failure "\nexit /b 0")
    else()
        set(_script "[ -n \"\${MOCCACHE_STATS}\" ] || exit 0\n")
        set(_ignore_failure " || true")
    endif()
    _qgc_script_env_default(_script MOCCACHE_DIR "${CMAKE_SOURCE_DIR}/.cache/moccache")
    _qgc_script_env_default(_script MOCCACHE_BASEDIR "${CMAKE_BINARY_DIR}")
    string(APPEND _script "\"${python}\" \"${launcher_py}\" --show-stats --build-dir \"${CMAKE_BINARY_DIR}\"${_ignore_failure}\n")
    _qgc_write_script(_path moccache-stats "${_script}")
    set(${out_var}
        "${_path}"
        PARENT_SCOPE
    )
endfunction()

# ----------------------------------------------------------------------------
# _qgc_verify_moccache_python
# find_program VALIDATOR: moccache targets the Python in tools/.python-version; an
# older interpreter would fail on every moc invocation, so reject it and let
# qgc_config_moccache fall back to plain moc.
# ----------------------------------------------------------------------------
function(_qgc_verify_moccache_python _ok _path)
    file(STRINGS "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/.python-version" _minimum LIMIT_COUNT 1)
    execute_process(
        COMMAND "${_path}" -c "import sys; sys.exit(sys.version_info < tuple(map(int, sys.argv[1].split('.'))))" "${_minimum}"
        RESULT_VARIABLE _res
        OUTPUT_QUIET ERROR_QUIET
    )
    if(NOT _res EQUAL 0)
        set(${_ok}
            FALSE
            PARENT_SCOPE
        )
    endif()
endfunction()

# ----------------------------------------------------------------------------
# qgc_config_moccache
# Routes AUTOMOC through the tools/moccache package so moc output is cached across
# clean builds. Must be called after find_package(Qt6).
# ----------------------------------------------------------------------------
function(qgc_config_moccache)
    if(DEFINED CMAKE_AUTOMOC_EXECUTABLE AND NOT CMAKE_AUTOMOC_EXECUTABLE STREQUAL "")
        return()
    endif()

    if(CMAKE_HOST_WIN32 AND CMAKE_VERSION VERSION_LESS 3.29)
        message(STATUS "QGC: CMake 3.29 or newer is required for moccache on Windows")
        return()
    endif()

    set(_moccache_core_py "${CMAKE_SOURCE_DIR}/tools/moccache/core.py")
    if(NOT EXISTS "${_moccache_core_py}" OR NOT TARGET Qt6::moc)
        return()
    endif()

    # find_program skips VALIDATOR for a cached result; recheck one left by an older configure.
    if(QGC_MOCCACHE_PYTHON)
        set(_python_ok TRUE)
        _qgc_verify_moccache_python(_python_ok "${QGC_MOCCACHE_PYTHON}")
        if(NOT _python_ok)
            unset(QGC_MOCCACHE_PYTHON CACHE)
        endif()
    endif()
    # The interpreter the build already uses (the tools environment's) when it is new enough.
    if(NOT QGC_MOCCACHE_PYTHON AND Python3_EXECUTABLE)
        set(_python_ok TRUE)
        _qgc_verify_moccache_python(_python_ok "${Python3_EXECUTABLE}")
        if(_python_ok)
            set(QGC_MOCCACHE_PYTHON
                "${Python3_EXECUTABLE}"
                CACHE FILEPATH "Python interpreter that runs moccache"
            )
        endif()
    endif()
    find_program(QGC_MOCCACHE_PYTHON NAMES python3 python VALIDATOR _qgc_verify_moccache_python)
    if(NOT QGC_MOCCACHE_PYTHON)
        message(STATUS "QGC: no Python that meets tools/.python-version found - building without moc caching")
        return()
    endif()

    get_target_property(_real_moc Qt6::moc IMPORTED_LOCATION)
    if(NOT _real_moc)
        get_target_property(_real_moc Qt6::moc IMPORTED_LOCATION_RELEASE)
    endif()
    if(NOT _real_moc OR NOT EXISTS "${_real_moc}")
        message(STATUS "QGC: real moc not found - building without moc caching")
        return()
    endif()

    # Importing moccache from a stub lets Python reuse its cached bytecode on every moc run
    set(_launcher_py "${CMAKE_SOURCE_DIR}/tools/moccache_launcher.py")
    set(_script "")
    _qgc_script_moccache_env(_script)
    _qgc_script_run(_script "\"${QGC_MOCCACHE_PYTHON}\" \"${_launcher_py}\" --real-moc \"${_real_moc}\"")
    _qgc_write_script(_moccache_wrapper moccache-launcher "${_script}")

    _qgc_write_moccache_stats_script("${QGC_MOCCACHE_PYTHON}" "${_launcher_py}" _moccache_stats)

    set_property(GLOBAL PROPERTY QGC_MOCCACHE_EXECUTABLE "${_moccache_wrapper}")
    set_property(GLOBAL PROPERTY QGC_MOCCACHE_STATS_EXECUTABLE "${_moccache_stats}")
    message(STATUS "QGC: Using moccache for AUTOMOC (${_real_moc})")
endfunction()

# Apply the configured moccache launcher to every AUTOMOC target and print
# this build's hit/miss stats after the main executable links (when
# MOCCACHE_STATS is set). Ninja only: the per-build scoping needs .ninja_log.
# Must be called after all AUTOMOC properties have been configured.
function(qgc_apply_moccache)
    get_property(_moccache_wrapper GLOBAL PROPERTY QGC_MOCCACHE_EXECUTABLE)
    if(_moccache_wrapper)
        qgc_get_directories(_directories "${CMAKE_SOURCE_DIR}")
        qgc_get_targets(_targets ${_directories})
        foreach(_target IN LISTS _targets)
            get_target_property(_automoc ${_target} AUTOMOC)
            get_property(
                _automoc_executable_set
                TARGET ${_target}
                PROPERTY AUTOMOC_EXECUTABLE
                SET
            )
            if(_automoc AND NOT _automoc_executable_set)
                set_property(TARGET ${_target} PROPERTY AUTOMOC_EXECUTABLE "${_moccache_wrapper}")
                if(CMAKE_HOST_WIN32)
                    # Leave room for the Python launcher below cmd.exe's 8191-character limit.
                    set_property(TARGET ${_target} PROPERTY AUTOGEN_COMMAND_LINE_LENGTH_MAX 7000)
                endif()
            endif()
        endforeach()
    endif()

    get_property(_moccache_stats GLOBAL PROPERTY QGC_MOCCACHE_STATS_EXECUTABLE)
    if(_moccache_stats
       AND TARGET ${CMAKE_PROJECT_NAME}
       AND CMAKE_GENERATOR MATCHES "Ninja"
    )
        add_custom_command(
            TARGET ${CMAKE_PROJECT_NAME}
            POST_BUILD
            COMMAND "${_moccache_stats}"
            COMMENT "moccache stats"
            VERBATIM
        )
    endif()
endfunction()

# Finds the program of the imported tool target, which may already be the launcher named launcher, and the
# properties that hold its location.
function(_qgc_get_imported_tool target launcher out_location out_properties)
    set(_properties IMPORTED_LOCATION)
    get_target_property(_configs ${target} IMPORTED_CONFIGURATIONS)
    if(_configs)
        foreach(_config IN LISTS _configs)
            list(APPEND _properties IMPORTED_LOCATION_${_config})
        endforeach()
    endif()

    set(_tool "")
    foreach(_property IN LISTS _properties)
        get_target_property(_location ${target} ${_property})
        if(_location
           AND NOT _location MATCHES "/${launcher}(\\.cmd)?$"
           AND EXISTS "${_location}"
        )
            set(_tool "${_location}")
            break()
        endif()
    endforeach()
    set(${out_location}
        "${_tool}"
        PARENT_SCOPE
    )
    set(${out_properties}
        "${_properties}"
        PARENT_SCOPE
    )
endfunction()

# ----------------------------------------------------------------------------
# qgc_config_rcc_launcher
# Routes Qt6::rcc through a launcher that:
# - pins the file timestamps rcc embeds in generated resources. Otherwise every
#   fresh checkout changes each qrc_*.cpp and defeats the compiler cache. An
#   exported QT_RCC_SOURCE_DATE_OVERRIDE or SOURCE_DATE_EPOCH still takes precedence.
# - lowers rcc's default zstd level from 19 to 9: about 10x faster for ~2% more
#   resource data. Options a resource passes itself come later and still win.
# Must be called after find_package(Qt6).
# ----------------------------------------------------------------------------
function(qgc_config_rcc_launcher)
    if(NOT TARGET Qt6::rcc)
        return()
    endif()

    _qgc_get_imported_tool(Qt6::rcc rcc-launcher _real_rcc _location_properties)
    if(NOT _real_rcc)
        message(STATUS "QGC: rcc not found - rcc launcher not used")
        return()
    endif()

    # rcc treats 0 as unset; any other fixed value keeps its output byte-identical.
    set(_script "")
    _qgc_script_env_default(_script QT_RCC_SOURCE_DATE_OVERRIDE 1)
    if(CMAKE_HOST_WIN32)
        # Started through cmd.exe without a console window (as by AUTOGEN's generate-time
        # `rcc -h` on CI), rcc shows help and errors in a message box and blocks forever.
        string(APPEND _script "set \"QT_COMMAND_LINE_PARSER_NO_GUI_MESSAGE_BOXES=1\"\n")
    endif()
    # Qt passes --no-zstd, which rejects --compress-algo zstd, when the target QtCore lacks zstd.
    set(_rcc_command "\"${_real_rcc}\"")
    if(QT_FEATURE_zstd)
        string(APPEND _rcc_command " --compress-algo zstd --compress 9")
    endif()
    _qgc_script_run(_script "${_rcc_command}")
    _qgc_write_script(_launcher rcc-launcher "${_script}")

    foreach(_property IN LISTS _location_properties)
        set_property(TARGET Qt6::rcc PROPERTY ${_property} "${_launcher}")
    endforeach()
    message(STATUS "QGC: Using rcc launcher (${_real_rcc})")
endfunction()

# ----------------------------------------------------------------------------
# qgc_config_qmlcachegen_launcher
# Makes qmlcachegen wait for the type descriptions and QML files of every module. Qt has it wait for its own
# module's only, and it compiles less of a file to C++, without an error, when those of an import are missing.
# Every qmlcachegen step depends on the program it runs, so Qt6::qmlcachegen becomes a launcher that the build
# creates after them (qgc_order_qmlcachegen). Ninja only: it orders steps of different directories by file.
# With moccache, the launcher also caches the output.
# Must be called after find_package(Qt6) and qgc_config_moccache, and before the first QML module.
# ----------------------------------------------------------------------------
function(qgc_config_qmlcachegen_launcher)
    # Custom builds keep AUTOGEN_ORIGIN_DEPENDS. Waiting for all modules here would make
    # the core's moc wait for its linked libraries to compile QML using that same moc output.
    if(QT_QML_NO_CACHEGEN
       OR QGC_CUSTOM_BUILD
       OR NOT TARGET Qt6::qmlcachegen
       OR NOT CMAKE_GENERATOR MATCHES "Ninja"
    )
        return()
    endif()

    _qgc_get_imported_tool(Qt6::qmlcachegen qmlcachegen-launcher _real_qmlcachegen _location_properties)
    if(NOT _real_qmlcachegen)
        message(STATUS "QGC: qmlcachegen not found - qmlcachegen launcher not used")
        return()
    endif()

    set(_script "")
    set(_command "\"${_real_qmlcachegen}\"")
    get_property(_moccache_launcher GLOBAL PROPERTY QGC_MOCCACHE_EXECUTABLE)
    if(_moccache_launcher)
        _qgc_script_moccache_env(_script)
        set(_command "\"${QGC_MOCCACHE_PYTHON}\" \"${CMAKE_SOURCE_DIR}/tools/moccache_launcher.py\" --qmlcachegen ${_command} \"${CMAKE_BINARY_DIR}/qmlcachegen-index\"")
    endif()
    _qgc_script_run(_script "${_command}")
    _qgc_write_script(_template qmlcachegen-launcher-template "${_script}")
    string(REPLACE "qmlcachegen-launcher-template" "qmlcachegen-launcher" _launcher "${_template}")

    foreach(_property IN LISTS _location_properties)
        set_property(TARGET Qt6::qmlcachegen PROPERTY ${_property} "${_launcher}")
    endforeach()
    set_property(GLOBAL PROPERTY QGC_QMLCACHEGEN_TEMPLATE "${_template}")
    set_property(GLOBAL PROPERTY QGC_QMLCACHEGEN_LAUNCHER "${_launcher}")
endfunction()

# Qt defines the custom commands in the module's directory. CMake can only append dependencies there.
macro(QGC_ADD_QML_MODULE target)
    qt_add_qml_module(${target} ${ARGN})
    _qgc_track_qml_imports(${target})
endmacro()

# Use Qt's output paths only when the active kit exposes them.
function(_qgc_track_qml_imports target)
    get_property(_launcher GLOBAL PROPERTY QGC_QMLCACHEGEN_LAUNCHER)
    get_property(_cache GLOBAL PROPERTY QGC_MOCCACHE_EXECUTABLE)
    if(NOT _launcher
       OR NOT _cache
       OR NOT COMMAND _qt_internal_qml_get_cachegen_compiled_file
    )
        return()
    endif()

    get_property(
        _inputs
        TARGET ${target}
        PROPERTY QT_QML_MODULE_QML_FILES
    )
    get_target_property(_sources ${target} SOURCES)
    foreach(_input IN LISTS _inputs)
        _qt_internal_qml_get_cachegen_compiled_file(TARGET "${target}" SOURCE_QML_FILE_PATH "${_input}" OUT_VAR_GENERATED_CPP_FILE_PATH _cpp)
        if(_cpp IN_LIST _sources)
            set(_stamp "${_cpp}.imports")
            # APPEND adds a dependency to Qt's existing command.
            # cmake-lint: disable=C0113,E1125
            add_custom_command(
                OUTPUT "${_cpp}"
                APPEND
                DEPENDS "${_stamp}"
            )
            set_property(GLOBAL APPEND PROPERTY QGC_QML_IMPORT_STAMPS "${_stamp}")
            set_property(GLOBAL APPEND_STRING PROPERTY QGC_QML_IMPORT_INPUTS "${_stamp}\t${_input}\n")
        endif()
    endforeach()
endfunction()

# Sets out_var to the files that qmlcachegen reads from the QML modules in the whole build.
function(_qgc_get_qml_module_files out_var)
    set(_files "")
    qgc_get_directories(_directories "${CMAKE_SOURCE_DIR}")
    qgc_get_targets(_targets ${_directories})
    foreach(_target IN LISTS _targets)
        get_target_property(_types ${_target} QT_QML_MODULE_PLUGIN_TYPES_FILE)
        if(_types)
            list(APPEND _files "${_types}")
        endif()
        get_target_property(_output_dir ${_target} QT_QML_MODULE_OUTPUT_DIRECTORY)
        if(_output_dir)
            get_target_property(_no_qmldir ${_target} QT_QML_MODULE_NO_GENERATE_QMLDIR)
            if(NOT _no_qmldir)
                list(APPEND _files "${_output_dir}/qmldir")
                get_property(
                    _extra
                    TARGET ${_target}
                    PROPERTY _qt_internal_extra_qmldirs
                )
                list(APPEND _files ${_extra})
            endif()
        endif()
        if(TARGET ${_target}_copy_qml)
            # The stamp of the step that copies the module's QML files next to its qmldir
            get_target_property(_binary_dir ${_target} BINARY_DIR)
            list(APPEND _files "${_binary_dir}/.qt/${_target}_qml.txt")
        endif()
    endforeach()
    set(${out_var}
        "${_files}"
        PARENT_SCOPE
    )
endfunction()

# Index the complete module tree before compiling QML. Without per-file dependencies, refresh the launcher for every importer.
function(qgc_order_qmlcachegen)
    get_property(_template GLOBAL PROPERTY QGC_QMLCACHEGEN_TEMPLATE)
    get_property(_launcher GLOBAL PROPERTY QGC_QMLCACHEGEN_LAUNCHER)
    if(NOT _launcher)
        return()
    endif()

    get_property(_moccache_launcher GLOBAL PROPERTY QGC_MOCCACHE_EXECUTABLE)
    if(_moccache_launcher)
        set(_index "${CMAKE_BINARY_DIR}/qmlcachegen-index")
        get_property(_stamps GLOBAL PROPERTY QGC_QML_IMPORT_STAMPS)
        if(_stamps)
            get_property(_inputs GLOBAL PROPERTY QGC_QML_IMPORT_INPUTS)
            set(_manifest "${_index}.inputs")
            _qgc_write_if_changed("${_manifest}" "${_inputs}")
            set(_selective --inputs "${_manifest}")
        endif()
        set(_index_command
            COMMAND "${QGC_MOCCACHE_PYTHON}" "${CMAKE_SOURCE_DIR}/tools/moccache_launcher.py" --index-qml --launcher "${_launcher}" ${_selective} "${_index}"
            "${QT_QML_OUTPUT_DIRECTORY}" "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_QML}" BYPRODUCTS "${_index}" ${_stamps} DEPENDS ${_manifest}
            "${CMAKE_SOURCE_DIR}/tools/moccache/qml.py"
        )
    else()
        set(_index_command COMMAND "${CMAKE_COMMAND}" -E touch "${_launcher}")
    endif()

    _qgc_get_qml_module_files(_module_files)
    add_custom_command(
        OUTPUT "${_launcher}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_template}" "${_launcher}" ${_index_command}
        DEPENDS "${_template}" ${_module_files}
        COMMENT "Creating the qmlcachegen launcher"
        VERBATIM
    )
    add_custom_target(
        qgc_qmlcachegen_launcher
        DEPENDS "${_launcher}"
        COMMENT "Preparing qmlcachegen"
    )
endfunction()
