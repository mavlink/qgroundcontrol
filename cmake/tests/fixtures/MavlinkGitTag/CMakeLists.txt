cmake_minimum_required(VERSION 3.25)

project(QGCMavlinkGitTagCache NONE)

foreach(_required IN ITEMS QGC_MODULE_DIR QGC_MAVLINK_GIT_TAG_DEFAULT)
    if(NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
        message(FATAL_ERROR "${_required} is required")
    endif()
endforeach()

include("${QGC_MODULE_DIR}/modules/MavlinkGitTag.cmake")
if(DEFINED QGC_TEST_NORMAL_OVERRIDE)
    set(QGC_MAVLINK_GIT_TAG "${QGC_TEST_NORMAL_OVERRIDE}")
endif()
qgc_set_mavlink_git_tag_default("${QGC_MAVLINK_GIT_TAG_DEFAULT}")
if(DEFINED QGC_TEST_CACHE_OVERRIDE)
    set(QGC_MAVLINK_GIT_TAG
        "${QGC_TEST_CACHE_OVERRIDE}"
        CACHE STRING "Custom MAVLink tag" FORCE
    )
endif()

file(WRITE "${CMAKE_BINARY_DIR}/mavlink-tag.txt" "${QGC_MAVLINK_GIT_TAG}")
