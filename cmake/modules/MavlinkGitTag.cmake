include_guard(GLOBAL)

# qgc_set_mavlink_git_tag_default(<default>) advances cached project pins while preserving custom values.
function(qgc_set_mavlink_git_tag_default default)
    if(DEFINED _QGC_MAVLINK_GIT_TAG_DEFAULT)
        set(_previous_default "${_QGC_MAVLINK_GIT_TAG_DEFAULT}")
    else()
        set(_previous_default "87da370c02e40f6f9a2eacf1b162d7f07e640467")
    endif()

    if(NOT DEFINED QGC_MAVLINK_GIT_TAG)
        set(QGC_MAVLINK_GIT_TAG
            "${default}"
            CACHE STRING "MAVLink repository commit/tag"
        )
    elseif(QGC_MAVLINK_GIT_TAG STREQUAL "${_previous_default}")
        set(QGC_MAVLINK_GIT_TAG
            "${default}"
            CACHE STRING "MAVLink repository commit/tag" FORCE
        )
    endif()

    set(_QGC_MAVLINK_GIT_TAG_DEFAULT
        "${default}"
        CACHE INTERNAL "QGC default MAVLink repository commit/tag" FORCE
    )
endfunction()
