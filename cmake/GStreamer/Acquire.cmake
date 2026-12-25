# Acquiring a GStreamer SDK: qgc_gst_acquire_sdk downloads a platform's packages (Packages.cmake) into
# CPM_SOURCE_CACHE and extracts them once into the SDK tree, and the per-platform acquirers in acquire/<platform>.cmake,
# included at the end, name the packages, the cache directory and the extractor. CI keys its cache of the extracted
# trees on this file, acquire/, Packages.cmake and the gstreamer section of .github/build-config.json without its plugin
# lists (.github/actions/cache/action.yml), so keep everything that decides an extracted tree in those files and
# nothing else.

include_guard(GLOBAL)

include("${CMAKE_CURRENT_LIST_DIR}/Packages.cmake")

# _qgc_gst_publish_tree(<dir> <stamp> <extract_function> <archives>)
# Replaces <dir> with a fresh extraction: <extract_function>(<staging> <archives> <name>), <name> being <dir>'s file name,
# must create and fill <staging>, which is then stamped with <stamp> in .complete and renamed to <dir>, so <dir> only ever
# exists complete. The caller must hold the cache lock (see qgc_gst_acquire_sdk).
function(_qgc_gst_publish_tree dir stamp extract_function archives)
    if(EXISTS "${dir}")
        message(STATUS "GStreamer: ${dir} is incomplete or from another archive; extracting again")
    endif()
    set(_staging "${dir}.partial")
    file(REMOVE_RECURSE "${dir}" "${_staging}")
    cmake_path(GET dir FILENAME _name)
    cmake_language(CALL ${extract_function} "${_staging}" "${archives}" "${_name}")
    if(NOT IS_DIRECTORY "${_staging}")
        message(FATAL_ERROR "GStreamer: ${extract_function} did not create ${_staging}")
    endif()
    file(WRITE "${_staging}/.complete" "${stamp}")

    # Freshly written files can briefly hold the directory open on Windows (e.g. antivirus scans).
    foreach(_attempt IN ITEMS 1 2 3 4 5)
        file(RENAME "${_staging}" "${dir}" RESULT _rename_result)
        if(_rename_result EQUAL 0)
            return()
        endif()
        execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 2)
    endforeach()
    message(FATAL_ERROR "GStreamer: could not move ${_staging} to ${dir}: ${_rename_result}")
endfunction()

# qgc_gst_acquire_sdk(PLATFORM <platform> VERSION <version> CACHE_SUBDIR <subdir>
#                     ARCHIVES <primary> [<devel>] CONTENT <name>
#                     EXTRACT_FUNCTION <command> CONTENT_DIR_OUT <var>)
# Downloads the SDK archive(s) for <platform> (the second one as <platform>_devel) into
# <cache>/<subdir> and extracts them once, with <command>(<staging> <archives> <name>), into
# <cache>/<subdir>/<name>, returned in CONTENT_DIR_OUT. <subdir> must name the version. Every archive must be pinned
# in build-config.json and is verified against that checksum; a tree already extracted from the pinned archives is used
# without downloading them.
# <cache> is CPM_SOURCE_CACHE, which the top-level CMakeLists.txt always sets, so build directories and CI jobs
# share it. Concurrent configures are serialized on <cache>/<subdir>/.lock, and the extracted
# tree is stamped with the archive hashes; see _qgc_gst_publish_tree.
# Records the upstream packages as "<url>|<sha256>" entries in the INTERNAL cache entry QGC_GST_RESOLVED_PACKAGES, which
# the SDK's notice (Notice.cmake) and SBOM entry (generate_cpm_sbom.py) name.
function(qgc_gst_acquire_sdk)
    # CI tooling reads QGC_GST_RESOLVED_PACKAGES from CMakeCache.txt, so it keeps the public QGC_ prefix like
    # SdkState.cmake's entries.
    # cmake-lint: disable=C0103
    cmake_parse_arguments(PARSE_ARGV 0 ARG "" "PLATFORM;VERSION;CACHE_SUBDIR;CONTENT;EXTRACT_FUNCTION;CONTENT_DIR_OUT" "ARCHIVES")
    _qgc_gst_check_args(
        qgc_gst_acquire_sdk
        PLATFORM
        VERSION
        CACHE_SUBDIR
        ARCHIVES
        CONTENT
        EXTRACT_FUNCTION
        CONTENT_DIR_OUT
    )
    list(LENGTH ARG_ARCHIVES _archive_count)
    set(_packages ${ARG_PLATFORM})
    if(_archive_count EQUAL 2)
        list(APPEND _packages ${ARG_PLATFORM}_devel)
    elseif(_archive_count GREATER 2)
        message(FATAL_ERROR "qgc_gst_acquire_sdk: ARCHIVES takes a primary and an optional devel archive")
    endif()
    if(NOT COMMAND ${ARG_EXTRACT_FUNCTION})
        message(FATAL_ERROR "qgc_gst_acquire_sdk: EXTRACT_FUNCTION '${ARG_EXTRACT_FUNCTION}' is not a command")
    endif()

    set(_cache_dir "${CPM_SOURCE_CACHE}/${ARG_CACHE_SUBDIR}")
    file(MAKE_DIRECTORY "${_cache_dir}")
    set(_lock "${_cache_dir}/.lock")
    file(
        LOCK "${_lock}"
        GUARD FUNCTION
        TIMEOUT 0
        RESULT_VARIABLE _lock_result
    )
    if(NOT _lock_result EQUAL 0)
        message(STATUS "GStreamer: waiting for another configure to release ${_lock}")
        file(
            LOCK "${_lock}"
            GUARD FUNCTION
            TIMEOUT 1800
            RESULT_VARIABLE _lock_result
        )
        if(NOT _lock_result EQUAL 0)
            message(FATAL_ERROR "GStreamer: could not lock ${_lock}: ${_lock_result}")
        endif()
    endif()

    set(_stamp "")
    set(_resolved "")
    foreach(_archive _package IN ZIP_LISTS ARG_ARCHIVES _packages)
        qgc_gst_get_pinned_checksum(${_package} ${ARG_VERSION} _pin)
        qgc_gst_get_package_url(${_package} ${ARG_VERSION} _url)
        string(APPEND _stamp "${_archive}=${_pin}\n")
        string(REPLACE "SHA256=" "" _sha256 "${_pin}")
        list(APPEND _resolved "${_url}|${_sha256}")
    endforeach()

    # A tree stamped with the pinned checksums is used without hashing, or even having, its archives: CI caches keep
    # only the tree.
    set(_content_dir "${_cache_dir}/${ARG_CONTENT}")
    set(_existing_stamp "")
    if(EXISTS "${_content_dir}/.complete")
        file(READ "${_content_dir}/.complete" _existing_stamp)
    endif()
    if(NOT _existing_stamp STREQUAL _stamp)
        foreach(_archive _package IN ZIP_LISTS ARG_ARCHIVES _packages)
            _qgc_gst_download_archive(${_package} ${ARG_VERSION} "${_archive}" "${_cache_dir}")
        endforeach()
        list(TRANSFORM ARG_ARCHIVES PREPEND "${_cache_dir}/")
        _qgc_gst_publish_tree("${_content_dir}" "${_stamp}" ${ARG_EXTRACT_FUNCTION} "${ARG_ARCHIVES}")
    endif()
    set(QGC_GST_RESOLVED_PACKAGES
        "${_resolved}"
        CACHE INTERNAL "Upstream packages (<url>|<sha256>) of the auto-downloaded GStreamer SDK"
    )
    set(${ARG_CONTENT_DIR_OUT}
        "${_content_dir}"
        PARENT_SCOPE
    )
endfunction()

foreach(_qgc_gst_acquire_platform IN ITEMS Windows MacOS Android IOS)
    include("${CMAKE_CURRENT_LIST_DIR}/acquire/${_qgc_gst_acquire_platform}.cmake")
endforeach()
