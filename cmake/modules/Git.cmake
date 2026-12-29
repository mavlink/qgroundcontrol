# ----------------------------------------------------------------------------
# QGroundControl Git Configuration
# Extracts version information and metadata from Git repository
# ----------------------------------------------------------------------------

include_guard(GLOBAL)

find_package(Git QUIET)

configure_file("${CMAKE_SOURCE_DIR}/src/qgc_version.h.in" "${CMAKE_BINARY_DIR}/qgc_version.h" @ONLY)

if(NOT GIT_FOUND OR NOT EXISTS "${CMAKE_SOURCE_DIR}/.git")
    message(WARNING "QGC: Git not found or not a git repository. Using fallback version info.")
    set(QGC_GIT_BRANCH "unknown")
    set(QGC_GIT_HASH "0000000")
    set(QGC_GIT_DIRTY FALSE)
    set(QGC_APP_VERSION_STR "v0.0.0")
    set(QGC_APP_VERSION "0.0.0")
    set(QGC_APP_VERSION_MAJOR "0")
    set(QGC_APP_VERSION_MINOR "0")
    set(QGC_APP_VERSION_PATCH "0")
    set(QGC_APP_VERSION_DEV "0")
    string(TIMESTAMP QGC_APP_DATE "%Y-%m-%dT%H:%M:%S%z" UTC)
else()
    include("${CMAKE_CURRENT_LIST_DIR}/GitRevision.cmake")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" status --porcelain --untracked-files=normal
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        OUTPUT_VARIABLE _git_status
        OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE _git_dirty_result
        ERROR_QUIET
    )
    if(_git_dirty_result EQUAL 0 AND NOT _git_status)
        set(QGC_GIT_DIRTY FALSE)
    else()
        set(QGC_GIT_DIRTY TRUE)
    endif()
endif()

# Keep revision changes out of the shared header and out of unity and precompiled header builds.
function(qgc_add_version_source target)
    set(_source "${CMAKE_BINARY_DIR}/qgc_version.cc")
    configure_file("${CMAKE_SOURCE_DIR}/src/qgc_version.cc.in" "${_source}" @ONLY)
    set_source_files_properties(
        "${_source}"
        PROPERTIES
            SKIP_AUTOGEN ON
            SKIP_UNITY_BUILD_INCLUSION ON
            SKIP_PRECOMPILE_HEADERS ON
    )
    target_sources(
        ${target}
        PRIVATE
            "${_source}"
    )
    if(NOT GIT_FOUND OR NOT EXISTS "${CMAKE_SOURCE_DIR}/.git")
        return()
    endif()

    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse --absolute-git-dir
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        OUTPUT_VARIABLE _qgc_git_dir
        OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY
    )
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse --git-common-dir
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        OUTPUT_VARIABLE _qgc_git_common_dir
        OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY
    )
    get_filename_component(_qgc_git_common_dir "${_qgc_git_common_dir}" ABSOLUTE BASE_DIR "${CMAKE_SOURCE_DIR}")

    # A branch switch changes which ref we watch. Tags can change without moving HEAD.
    file(
        GLOB_RECURSE _tags CONFIGURE_DEPENDS
        LIST_DIRECTORIES false
        "${_qgc_git_common_dir}/refs/tags/*"
    )
    file(GLOB _packed CONFIGURE_DEPENDS "${_qgc_git_common_dir}/packed-refs" "${_qgc_git_dir}/commondir")
    set_property(
        DIRECTORY
        APPEND
        PROPERTY CMAKE_CONFIGURE_DEPENDS "${_qgc_git_dir}/HEAD" ${_tags} ${_packed}
    )

    # The HEAD reflog follows commits even when Git packs or unpacks the branch ref. A loose ref can
    # disappear between builds, so it cannot be a required input to Ninja's revision command.
    file(GLOB _reflog CONFIGURE_DEPENDS "${_qgc_git_dir}/logs/HEAD")
    if(NOT CMAKE_GENERATOR STREQUAL "Ninja"
       OR ANDROID
       OR QGC_CUSTOM_BUILD
       OR NOT _reflog
    )
        # Android's versionCode and custom overlays can consume the commit count at configure time.
        file(READ "${_qgc_git_dir}/HEAD" _head LIMIT 4096)
        if(_head MATCHES "^ref: ([^\r\n]+)")
            file(GLOB _ref CONFIGURE_DEPENDS "${_qgc_git_common_dir}/${CMAKE_MATCH_1}" "${_qgc_git_dir}/${CMAKE_MATCH_1}")
            set_property(
                DIRECTORY
                APPEND
                PROPERTY CMAKE_CONFIGURE_DEPENDS ${_ref}
            )
        endif()
        set_property(
            DIRECTORY
            APPEND
            PROPERTY CMAKE_CONFIGURE_DEPENDS ${_reflog}
        )
        return()
    endif()

    # Ninja updates build.ninja's inputs before deciding whether to reconfigure. Only a change to
    # project(VERSION) should trigger a full configure when the branch advances.
    set(_version "${CMAKE_BINARY_DIR}/qgc-project-version.txt")
    _qgc_write_if_changed("${_version}" "${QGC_APP_VERSION}\n")
    set_property(
        DIRECTORY
        APPEND
        PROPERTY CMAKE_CONFIGURE_DEPENDS "${_version}"
    )

    get_property(_files GLOBAL PROPERTY QGC_REVISION_FILES)
    set(_templates "${_files}")
    list(TRANSFORM _templates APPEND ".in")
    set(_script "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/GitRevision.cmake")
    add_custom_command(
        OUTPUT "${_source}" "${_version}" ${_files}
        COMMAND "${CMAKE_COMMAND}" "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}" "-DQGC_BINARY_DIR=${CMAKE_BINARY_DIR}" "-DQGC_STABLE_BUILD=${QGC_STABLE_BUILD}"
                "-DQGC_REVISION_FILES=${_files}" -P "${_script}"
        DEPENDS ${_reflog} ${_templates} "${_script}" "${CMAKE_SOURCE_DIR}/src/qgc_version.cc.in"
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Updating Git revision"
        VERBATIM
    )
endfunction()
