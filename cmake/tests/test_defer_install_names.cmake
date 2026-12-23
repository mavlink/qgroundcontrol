cmake_minimum_required(VERSION 3.25)
include("${CMAKE_CURRENT_LIST_DIR}/_assert.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../install/DeferInstallNames.cmake")

qgc_test_sandbox(_root defer-install-names)

# cmakelang 0.6.13 does not recognize file(CHMOD).
# cmake-lint: disable=E1126

# Stands for the real tool: logs one line per start.
set(_tool "${_root}/real tool")
file(WRITE "${_tool}" "#!/bin/sh\necho \"$*\" >> '${_root}/starts'\n")
file(CHMOD "${_tool}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)

qgc_defer_install_names("${_tool}" "${_root}/deferred")
foreach(
    _arguments IN ITEMS "-change;a;A;App.app/one" "-change;a;A;App.app/two" "-delete_rpath;/sdk;App.app/one" "-change;b;B;${_root}/App.app/one" "-change;a;A;${_root}/App.app/one"
)
    execute_process(COMMAND install_name_tool ${_arguments} COMMAND_ERROR_IS_FATAL ANY)
endforeach()
execute_process(COMMAND install_name_tool -change "" missing App.app/two COMMAND_ERROR_IS_FATAL ANY)
file(READ "${_root}/starts" _starts)
qgc_test_assert_streq("only other options start the tool" "-delete_rpath /sdk App.app/one\n" "${_starts}")

file(REMOVE "${_root}/starts")
qgc_apply_install_names("${_tool}" "${_root}/deferred" "${_root}")
file(READ "${_root}/starts" _starts)
qgc_test_assert_streq("each file is changed once, in the recorded order" "-change a A -change b B ${_root}/App.app/one\n-change a A ${_root}/App.app/two\n" "${_starts}")

file(REMOVE "${_root}/starts")
qgc_defer_install_names("${_tool}" "${_root}/deferred")
qgc_apply_install_names("${_tool}" "${_root}/deferred" "${_root}")
if(EXISTS "${_root}/starts")
    message(FATAL_ERROR "ASSERT [a new deploy starts without the last one's changes]")
endif()
