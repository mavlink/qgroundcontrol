cmake_minimum_required(VERSION 3.25)

# A commit updates the version without reconfiguring Ninja. A change to the base version still
# needs to reconfigure, and Android needs the commit count at configure time.

include("${CMAKE_CURRENT_LIST_DIR}/_assert.cmake")

foreach(_required IN ITEMS QGC_MODULE_DIR FIXTURE_SOURCE_DIR WORK_DIR)
    if(NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
        message(FATAL_ERROR "${_required} is required")
    endif()
endforeach()

find_program(_qgc_git NAMES git)
if(NOT _qgc_git)
    message(STATUS "QGC_TEST_SKIPPED: git not found")
    return()
endif()

set(_repo "${WORK_DIR}/repo")
set(_build "${WORK_DIR}/build")
file(REMOVE_RECURSE "${WORK_DIR}")
file(COPY "${FIXTURE_SOURCE_DIR}/" DESTINATION "${_repo}")
file(COPY "${QGC_MODULE_DIR}/../src/qgc_version.h.in" "${QGC_MODULE_DIR}/../src/qgc_version.cc.in" DESTINATION "${_repo}/src")

# Covers the tags below, which a developer's tag.gpgSign would sign, and the git calls of each Git.cmake configure.
qgc_test_isolate_git("${WORK_DIR}/home")

# Runs git in the fixture repo with a fixed identity and no commit signing.
function(_qgc_git)
    execute_process(
        COMMAND "${_qgc_git}" -c user.name=QGC -c user.email=qgc@example.invalid -c commit.gpgsign=false ${ARGN}
        WORKING_DIRECTORY "${_repo}"
        RESULT_VARIABLE _result
        OUTPUT_VARIABLE _output
        ERROR_VARIABLE _error
    )
    if(NOT _result EQUAL 0)
        message(FATAL_ERROR "git ${ARGN} failed:\n${_output}${_error}")
    endif()
endfunction()

# Configures the fixture repo and returns its CMAKE_CONFIGURE_DEPENDS with symlinks resolved.
function(_qgc_configure out_var)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" ${ARGN} -S "${_repo}" -B "${_build}" "-DQGC_MODULE_DIR=${QGC_MODULE_DIR}"
        RESULT_VARIABLE _result
        OUTPUT_VARIABLE _output
        ERROR_VARIABLE _error
    )
    if(NOT _result EQUAL 0 OR _error MATCHES "Could not parse semantic version")
        message(FATAL_ERROR "Git fixture configure failed:\n${_output}${_error}")
    endif()
    file(READ "${_build}/configure-depends.txt" _depends)
    set(_real_depends "")
    foreach(_depend IN LISTS _depends)
        get_filename_component(_real "${_depend}" REALPATH)
        list(APPEND _real_depends "${_real}")
    endforeach()
    set(${out_var}
        "${_real_depends}"
        PARENT_SCOPE
    )
endfunction()

_qgc_git(init -q)
_qgc_git(symbolic-ref HEAD refs/heads/qgc-test)
_qgc_git(add -A)
_qgc_git(commit -q --no-verify --date=2001-02-03T04:05:06+00:00 -m initial)
get_filename_component(_git_dir "${_repo}/.git" REALPATH)

_qgc_configure(_depends --fresh -DANDROID=ON -DQGC_STABLE_BUILD=ON)
if(NOT "${_git_dir}/logs/HEAD" IN_LIST _depends)
    message(FATAL_ERROR "logs/HEAD is not a configure dependency: ${_depends}")
endif()
if("${_git_dir}/index" IN_LIST _depends)
    message(FATAL_ERROR ".git/index must not be a configure dependency: ${_depends}")
endif()
if(NOT "${_git_dir}/refs/heads/qgc-test" IN_LIST _depends)
    message(FATAL_ERROR "Loose branch ref is not a configure dependency: ${_depends}")
endif()
# Use the author date of the commit, including its time zone.
file(STRINGS "${_build}/qgc_version.cc" _date_line REGEX "QGC_APP_DATE")
# Strict ISO 8601 dates print UTC as "Z" in newer Git (2.55 on CI runners) and as "+00:00" in older Git (2.43).
if(NOT _date_line MATCHES "\"2001-02-03T04:05:06(\\+00:00|Z)\"")
    message(FATAL_ERROR "QGC_APP_DATE is not the commit date: ${_date_line}")
endif()
file(TIMESTAMP "${_build}/qgc_version.h" _version_header_mtime "%Y-%m-%dT%H:%M:%S.%f" UTC)

_qgc_git(pack-refs --all)
if(EXISTS "${_git_dir}/refs/heads/qgc-test")
    message(FATAL_ERROR "git pack-refs left the loose branch ref in place")
endif()

_qgc_configure(_depends)
if(NOT "${_git_dir}/logs/HEAD" IN_LIST _depends)
    message(FATAL_ERROR "logs/HEAD is not a configure dependency with packed refs: ${_depends}")
endif()
if(NOT "${_git_dir}/packed-refs" IN_LIST _depends)
    message(FATAL_ERROR "packed-refs is not a configure dependency: ${_depends}")
endif()
file(TIMESTAMP "${_build}/qgc_version.h" _reconfigured_mtime "%Y-%m-%dT%H:%M:%S.%f" UTC)
if(NOT _reconfigured_mtime STREQUAL _version_header_mtime)
    message(FATAL_ERROR "Reconfigure without a HEAD move rewrote qgc_version.h")
endif()

# Require the actual build outputs to agree with the version used by CMake and by CPack.
function(_qgc_expect_versions expected)
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${_build}" COMMAND_ERROR_IS_FATAL ANY)
    file(STRINGS "${_build}/qgc_version.cc" _description REGEX "QGC_APP_VERSION_STR")
    string(REGEX REPLACE ".*\"([^\"]+)\".*" "\\1" _description "${_description}")
    file(READ "${_build}/version.txt" _version)
    include("${_build}/release.cmake")
    execute_process(
        COMMAND "${_qgc_git}" rev-parse --short HEAD
        WORKING_DIRECTORY "${_repo}"
        OUTPUT_VARIABLE _hash
        OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY
    )
    if(NOT CPACK_DEBIAN_PACKAGE_RELEASE STREQUAL CPACK_RPM_PACKAGE_RELEASE OR NOT CPACK_DEBIAN_PACKAGE_RELEASE MATCHES "^([0-9]+)\\.g${_hash}$")
        message(FATAL_ERROR "Wrong package release for ${_hash}: ${CPACK_DEBIAN_PACKAGE_RELEASE}, ${CPACK_RPM_PACKAGE_RELEASE}")
    endif()
    set(_versions "${_description} ${_version} ${CMAKE_MATCH_1}")
    string(REGEX REPLACE "^${_hash} " "HASH " _versions "${_versions}")
    string(REGEX REPLACE "-g[0-9a-f]+ " "-gHASH " _versions "${_versions}")
    if(NOT _versions STREQUAL expected)
        message(FATAL_ERROR "Expected versions '${expected}' ${ARGN}, got '${_versions}'")
    endif()
endfunction()

# Commits a new file, <name>.txt, to the fixture repo.
function(_qgc_commit name)
    file(WRITE "${_repo}/${name}.txt" "${name}")
    _qgc_git(add -A)
    _qgc_git(commit -q --no-verify -m "${name}")
endfunction()

_qgc_expect_versions("HASH 0.0.0 0" "without a version tag")

# master carries an annotated vX.Y.Z-dev marker; daily builds count the commits since it.
_qgc_git(tag -a v9.8.7-dev -m "daily version base")
find_program(_ninja ninja)
if(_ninja)
    _qgc_configure(_depends --fresh -G Ninja)
else()
    _qgc_configure(_depends --fresh)
endif()
_qgc_expect_versions("v9.8.7-dev 9.8.7 0" "on a packed branch")
file(READ "${_build}/configure.log" _before)
_qgc_commit(second)
_qgc_expect_versions("v9.8.7-dev-1-gHASH 9.8.7 1" "one commit after the version marker")
file(READ "${_build}/configure.log" _after)
if(_ninja AND NOT _before STREQUAL _after)
    message(FATAL_ERROR "An ordinary commit reconfigured the Ninja build")
endif()
file(TIMESTAMP "${_build}/qgc_version.h" _header_after "%Y-%m-%dT%H:%M:%S.%f" UTC)
qgc_test_assert_streq("Stable application header" "${_version_header_mtime}" "${_header_after}")

# CI's rolling release moves a lightweight `daily` tag along master, so it is on HEAD or on a
# nearer ancestor than the marker. Neither may change a version.
_qgc_git(tag daily)
_qgc_expect_versions("v9.8.7-dev-1-gHASH 9.8.7 1" "with the daily tag on HEAD")
_qgc_commit(third)
_qgc_expect_versions("v9.8.7-dev-2-gHASH 9.8.7 2" "with the daily tag on the parent commit")
_qgc_git(tag -a latest -m "another tag that is not a version")
_qgc_expect_versions("v9.8.7-dev-2-gHASH 9.8.7 2" "with an annotated non-version tag on HEAD")

# A release tag on HEAD still names the version, with or without the v prefix.
_qgc_git(tag -a v9.8.7 -m release)
_qgc_expect_versions("v9.8.7 9.8.7 0" "on a release tag")
_qgc_commit(fourth)
_qgc_git(tag -a 9.9.0 -m "release without the v prefix")
_qgc_expect_versions("9.9.0 9.9.0 0" "on a version tag without the v prefix")

_qgc_git(pack-refs --all)
_qgc_expect_versions("9.9.0 9.9.0 0" "after packing the configured branch")
# Change the nearest version without creating a tag or switching branches.
_qgc_git(update-ref HEAD HEAD~1)
_qgc_expect_versions("v9.8.7 9.8.7 0" "after moving to an existing version tag")

_qgc_configure(_unused -DQGC_STABLE_BUILD=ON)
_qgc_git(update-ref HEAD HEAD~1)
_qgc_expect_versions("v9.8.7-dev-1-gHASH 9.8.7 1" "on a stable build after the marker")
file(STRINGS "${_build}/qgc_version.cc" _stable_date REGEX "QGC_APP_DATE")
qgc_test_assert_streq("Stable builds use the tag date" "${_date_line}" "${_stable_date}")

if(_ninja)
    file(RENAME "${_git_dir}/logs/HEAD" "${WORK_DIR}/saved-log")
    _qgc_expect_versions("v9.8.7-dev-1-gHASH 9.8.7 1" "without a HEAD reflog")
    file(RENAME "${WORK_DIR}/saved-log" "${_git_dir}/logs/HEAD")
    _qgc_expect_versions("v9.8.7-dev-1-gHASH 9.8.7 1" "after restoring the reflog")

    # Simulate switching to a branch that predates the generated version source.
    file(
        WRITE "${_repo}/CMakeLists.txt"
        [=[
cmake_minimum_required(VERSION 3.25)
project(OlderBranch LANGUAGES NONE)
file(WRITE "${CMAKE_BINARY_DIR}/version.txt" "older branch")
]=]
    )
    file(REMOVE "${_repo}/src/qgc_version.cc.in")
    _qgc_commit(older)
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${_build}" COMMAND_ERROR_IS_FATAL ANY)
    file(READ "${_build}/version.txt" _version)
    qgc_test_assert_streq("Reconfigured after switching branches" "older branch" "${_version}")
endif()
