include_guard(GLOBAL)

# Configure-time artifacts have a manifest next to the directory. Check every installed file, including headers
# that a consumer might need only after a later source edit.

# Sets <out_var> to the SHA-256 and path of every file under <dir>.
function(_qgc_list_artifact_files out_var dir)
    file(
        GLOB_RECURSE _files
        LIST_DIRECTORIES FALSE
        "${dir}/*"
    )
    set(_listing "")
    foreach(_file IN LISTS _files)
        file(SHA256 "${_file}" _sha256)
        file(RELATIVE_PATH _path "${dir}" "${_file}")
        string(APPEND _listing "${_sha256}  ${_path}\n")
    endforeach()
    set(${out_var}
        "${_listing}"
        PARENT_SCOPE
    )
endfunction()

# Makes the build reconfigure when a file under <dir> is deleted or changed.
function(_qgc_watch_installed_headers dir)
    file(
        GLOB_RECURSE _files
        LIST_DIRECTORIES FALSE
        "${dir}/*"
    )
    set_property(
        DIRECTORY
        APPEND
        PROPERTY CMAKE_CONFIGURE_DEPENDS ${_files}
    )
endfunction()

# Require both a complete manifest match and the files requested by the current consumer.
function(_qgc_check_artifact out_var dir)
    set(${out_var}
        FALSE
        PARENT_SCOPE
    )
    foreach(_required IN LISTS ARGN)
        if(NOT EXISTS "${dir}/${_required}")
            return()
        endif()
    endforeach()
    if(EXISTS "${dir}.sha256")
        file(READ "${dir}.sha256" _recorded)
        _qgc_list_artifact_files(_listing "${dir}")
        if(_listing AND _listing STREQUAL _recorded)
            set(${out_var}
                TRUE
                PARENT_SCOPE
            )
        endif()
    endif()
endfunction()

# Serialize only producers of the same entry. The builder installs into a sibling directory so an interrupted
# configure leaves neither a partial installation nor a manifest for it.
function(qgc_ensure_artifact dir builder)
    file(LOCK "${dir}.lock" GUARD FUNCTION)
    _qgc_check_artifact(_valid "${dir}" ${ARGN})
    if(_valid)
        return()
    endif()
    set(_stage "${dir}.partial")
    file(REMOVE_RECURSE "${_stage}")
    cmake_language(CALL "${builder}" "${_stage}")
    foreach(_required IN LISTS ARGN)
        if(NOT EXISTS "${_stage}/${_required}")
            message(FATAL_ERROR "QGC: ${builder} did not install ${_required}")
        endif()
    endforeach()
    _qgc_list_artifact_files(_listing "${_stage}")
    file(REMOVE_RECURSE "${dir}")
    file(RENAME "${_stage}" "${dir}")
    file(WRITE "${dir}.sha256" "${_listing}")
endfunction()

# Watch valid headers so the next build can repair a damaged installation.
function(qgc_check_installed_headers out_var dir)
    _qgc_check_artifact(_valid "${dir}")
    if(_valid)
        _qgc_watch_installed_headers("${dir}")
    endif()
    set(${out_var}
        "${_valid}"
        PARENT_SCOPE
    )
endfunction()

# qgc_record_installed_headers(<dir>)
# Records the files of a finished installation in <dir>.sha256.
function(qgc_record_installed_headers dir)
    _qgc_list_artifact_files(_listing "${dir}")
    file(WRITE "${dir}.sha256" "${_listing}")
    _qgc_watch_installed_headers("${dir}")
endfunction()
