cmake_minimum_required(VERSION 3.25)
include("${CMAKE_CURRENT_LIST_DIR}/../GStreamer/tests/_assert.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../modules/ApplePkgConfig.cmake")

qgc_test_sandbox(_root apple-pkg-config)
# Every search is confined to the sandbox, because the host may have a Homebrew of its own.
set(CMAKE_FIND_ROOT_PATH "${_root}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM ONLY)

# cmakelang 0.6.13 does not recognize file(CHMOD).
# cmake-lint: disable=E1126
function(_qgc_write_program path script)
    file(WRITE "${path}" "#!/bin/sh\n${script}\n")
    file(CHMOD "${path}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
endfunction()

# Python3_EXECUTABLE is FindPython3's name.
# cmake-lint: disable=C0103
set(Python3_EXECUTABLE "${_root}/venv/bin/python")
_qgc_write_program("${Python3_EXECUTABLE}" "echo /site-packages/pkgconf")
_qgc_write_program("${_root}/venv/bin/pkg-config" "")
_qgc_write_program("${_root}/macports/bin/pkg-config" "")

# Runs the lookup afresh with PATH set to <path>.
function(_qgc_expect case path expected)
    set(ENV{PATH} "${path}")
    unset(_found CACHE)
    qgc_find_apple_pkg_config(_found)
    qgc_test_assert_streq("${case}" "${expected}" "${_found}")
    qgc_test_pass("${case}")
endfunction()

_qgc_expect("no pkg-config on the host" "${_root}/empty" "/site-packages/pkgconf")
_qgc_expect("PATH leads to the package's launcher" "${_root}/venv/bin" "/site-packages/pkgconf")
_qgc_expect("PATH leads to another pkg-config" "${_root}/macports/bin" "${_root}/macports/bin/pkg-config")
_qgc_write_program("${_root}/opt/homebrew/bin/pkg-config" "")
_qgc_expect("Homebrew's comes first" "${_root}/macports/bin" "${_root}/opt/homebrew/bin/pkg-config")
