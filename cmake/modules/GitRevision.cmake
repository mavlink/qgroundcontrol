# Shared by the initial configure and Ninja's revision update. Both run with the repository as CMAKE_SOURCE_DIR.
if(CMAKE_SCRIPT_MODE_FILE)
    cmake_minimum_required(VERSION 3.25)
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../Helpers.cmake")

execute_process(
    COMMAND "${GIT_EXECUTABLE}" log -1 --format=%D%n%h
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    OUTPUT_VARIABLE _git_info
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
)
if(_git_info)
    string(REGEX REPLACE "\n.*" "" _git_refs "${_git_info}")
    string(REGEX REPLACE ".*\n" "" QGC_GIT_HASH "${_git_info}")
    # Extract branch from refs: "HEAD -> branch, origin/branch" → "branch"
    if(_git_refs MATCHES "HEAD -> ([^,]+)")
        set(QGC_GIT_BRANCH "${CMAKE_MATCH_1}")
    else()
        set(QGC_GIT_BRANCH "HEAD")
    endif()
else()
    set(QGC_GIT_BRANCH "unknown")
    set(QGC_GIT_HASH "0000000")
endif()

# ----------------------------------------------------------------------------
# Extract Version String from Git Tags
# ----------------------------------------------------------------------------
# Only tags that can name a version count. CI moves the `daily` tag of its rolling release along
# master, where it is nearer than the vX.Y.Z-dev marker and would otherwise be described.
set(_qgc_version_tags --match "v[0-9]*" --match "[0-9]*")
execute_process(
    COMMAND "${GIT_EXECUTABLE}" describe --always --tags ${_qgc_version_tags}
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    OUTPUT_VARIABLE QGC_APP_VERSION_STR
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
)
if(NOT QGC_APP_VERSION_STR)
    set(QGC_APP_VERSION_STR "v0.0.0")
endif()

# Commits since the nearest tag (git describe "-<N>-g<sha>" suffix; 0 on a tag).
# Feeds the Android versionCode Dev field so daily builds get unique codes.
if(QGC_APP_VERSION_STR MATCHES "-([0-9]+)-g[0-9a-f]+$")
    set(QGC_APP_VERSION_DEV "${CMAKE_MATCH_1}")
else()
    set(QGC_APP_VERSION_DEV "0")
endif()

# ----------------------------------------------------------------------------
# Extract Clean Version Tag
# ----------------------------------------------------------------------------
execute_process(
    COMMAND "${GIT_EXECUTABLE}" describe --tags --abbrev=0 ${_qgc_version_tags}
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    OUTPUT_VARIABLE QGC_APP_VERSION
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
)

# ----------------------------------------------------------------------------
# Extract Commit Date for Version Timestamp
# ----------------------------------------------------------------------------

if(QGC_STABLE_BUILD AND QGC_APP_VERSION)
    set(QGC_APP_DATE_VERSION "${QGC_APP_VERSION}")
else()
    # Daily builds and checkouts without a version tag use the last commit.
    set(QGC_APP_DATE_VERSION "HEAD")
endif()

execute_process(
    COMMAND "${GIT_EXECUTABLE}" log -1 --format=%aI "${QGC_APP_DATE_VERSION}"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    OUTPUT_VARIABLE QGC_APP_DATE
    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET
)
if(NOT QGC_APP_DATE)
    string(TIMESTAMP QGC_APP_DATE "%Y-%m-%dT%H:%M:%S%z" UTC)
endif()

# ----------------------------------------------------------------------------
# Parse Version Components (Major.Minor.Patch)
# ----------------------------------------------------------------------------
# A shallow checkout may have no reachable version tag. Keep the hash in QGC_APP_VERSION_STR.
if(NOT QGC_APP_VERSION)
    set(QGC_APP_VERSION "0.0.0")
endif()

# Strip 'v' prefix if present (e.g., v1.2.3 -> 1.2.3)
string(REGEX REPLACE "^v" "" QGC_APP_VERSION_CLEAN "${QGC_APP_VERSION}")

# Extract version components using regex. Only the numeric prefix goes to
# project(VERSION); suffixed marker tags like v5.2.0-dev stay in QGC_APP_VERSION_STR.
if(QGC_APP_VERSION_CLEAN MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)")
    set(QGC_APP_VERSION_MAJOR "${CMAKE_MATCH_1}")
    set(QGC_APP_VERSION_MINOR "${CMAKE_MATCH_2}")
    set(QGC_APP_VERSION_PATCH "${CMAKE_MATCH_3}")
    set(QGC_APP_VERSION "${QGC_APP_VERSION_MAJOR}.${QGC_APP_VERSION_MINOR}.${QGC_APP_VERSION_PATCH}")
else()
    # Fallback if version doesn't match expected format
    if(NOT CMAKE_SCRIPT_MODE_FILE)
        message(WARNING "QGC: Could not parse semantic version from Git tag: '${QGC_APP_VERSION_CLEAN}'. Using fallback 0.0.0")
    endif()
    set(QGC_APP_VERSION "0.0.0")
    set(QGC_APP_VERSION_MAJOR "0")
    set(QGC_APP_VERSION_MINOR "0")
    set(QGC_APP_VERSION_PATCH "0")
endif()

if(CMAKE_SCRIPT_MODE_FILE)
    include("${CMAKE_CURRENT_LIST_DIR}/../install/RevisionFile.cmake")
    qgc_arch_package_version(QGC_ARCH_PKGVER)
    configure_file("${CMAKE_SOURCE_DIR}/src/qgc_version.cc.in" "${QGC_BINARY_DIR}/qgc_version.cc" @ONLY)
    foreach(_output IN LISTS QGC_REVISION_FILES)
        configure_file("${_output}.in" "${_output}" @ONLY)
    endforeach()
    _qgc_write_if_changed("${QGC_BINARY_DIR}/qgc-project-version.txt" "${QGC_APP_VERSION}\n")
endif()
