include_guard(GLOBAL)

# Configure the package metadata now, retaining a template with just the fields that change on a commit.
function(qgc_configure_revision_file input output)
    configure_file("${input}" "${output}" @ONLY)
    foreach(_field IN LISTS ARGN)
        set(${_field} "@${_field}@")
    endforeach()
    configure_file("${input}" "${output}.in" @ONLY)
    set_property(GLOBAL APPEND PROPERTY QGC_REVISION_FILES "${output}")
endfunction()

# makepkg forbids hyphens in pkgver.
function(qgc_arch_package_version out_var)
    string(REGEX REPLACE "^v" "" _version "${QGC_APP_VERSION_STR}")
    string(REPLACE "-" "." _version "${_version}")
    set(${out_var}
        "${_version}"
        PARENT_SCOPE
    )
endfunction()
