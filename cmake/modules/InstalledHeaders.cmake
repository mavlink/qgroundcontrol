include_guard(GLOBAL)

# Headers that configure installs into the build directory, checked on each configure: a deleted, added or changed file
# means they must be installed again. A build reconfigures when one of them is deleted or changed.

# Sets <out_var> to the SHA-256 and path of every file under <dir>.
function(_qgc_list_installed_headers out_var dir)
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

# qgc_check_installed_headers(<out_var> <dir>)
# Sets <out_var> to whether <dir> holds exactly what qgc_record_installed_headers() recorded.
function(qgc_check_installed_headers out_var dir)
    set(${out_var}
        FALSE
        PARENT_SCOPE
    )
    if(NOT EXISTS "${dir}.sha256")
        return()
    endif()
    file(READ "${dir}.sha256" _recorded)
    _qgc_list_installed_headers(_listing "${dir}")
    if(_listing STREQUAL _recorded)
        _qgc_watch_installed_headers("${dir}")
        set(${out_var}
            TRUE
            PARENT_SCOPE
        )
    endif()
endfunction()

# qgc_record_installed_headers(<dir>)
# Records the files of a finished installation in <dir>.sha256.
function(qgc_record_installed_headers dir)
    _qgc_list_installed_headers(_listing "${dir}")
    file(WRITE "${dir}.sha256" "${_listing}")
    _qgc_watch_installed_headers("${dir}")
endfunction()
