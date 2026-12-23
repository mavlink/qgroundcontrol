include_guard(GLOBAL)

# qgc_find_apple_pkg_config(<out_var>)
# Sets the cache entry <out_var> to a pkg-config executable; an existing entry is kept. Homebrew's comes first, then one
# on PATH, then the tools environment's pkgconf package, which every macOS host has.
function(qgc_find_apple_pkg_config out_var)
    if(DEFINED CACHE{${out_var}} AND EXISTS "$CACHE{${out_var}}")
        return()
    endif()
    find_program(
        _qgc_pkg_config
        NAMES pkg-config pkgconf
        PATHS /opt/homebrew/bin /usr/local/bin
        NO_DEFAULT_PATH
    )
    if(NOT _qgc_pkg_config)
        find_program(_qgc_pkg_config NAMES pkg-config pkgconf)
    endif()
    # With the environment activated PATH leads to the package's Python launcher, which warns on stderr when
    # PKG_CONFIG_PATH is unset, so take the program behind it.
    get_filename_component(_python_dir "${Python3_EXECUTABLE}" DIRECTORY)
    cmake_path(IS_PREFIX _python_dir "${_qgc_pkg_config}" NORMALIZE _is_launcher)
    if(NOT _qgc_pkg_config OR (_python_dir AND _is_launcher))
        execute_process(
            COMMAND "${Python3_EXECUTABLE}" -c "import pkgconf; print(pkgconf.get_executable())"
            OUTPUT_VARIABLE _qgc_pkg_config
            OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
        )
    endif()
    if(NOT _qgc_pkg_config)
        message(FATAL_ERROR "Could not find pkg-config. Restore the tools environment's with:\n" "uv run --no-project --project tools python tools/setup/install_python.py scripts")
    endif()
    set(${out_var}
        "${_qgc_pkg_config}"
        CACHE FILEPATH "pkg-config executable" FORCE
    )
    unset(_qgc_pkg_config CACHE)
endfunction()
