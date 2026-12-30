cmake_minimum_required(VERSION 3.25)

project(QGCMAVLinkInputs NONE)

add_executable(Python3::Interpreter IMPORTED GLOBAL)
set_target_properties(
    Python3::Interpreter
    PROPERTIES
        IMPORTED_LOCATION "${Python_EXECUTABLE}"
)

set(MAVLINK_ENABLE_CXX OFF)
set(MAVLINK_DIALECT "${QGC_MAVLINK_DIALECT}")
set(CMAKE_PROJECT_mavlink_INCLUDE "${QGC_SOURCE_DIR}/src/MAVLink/MAVLinkInputs.cmake")
add_subdirectory("${CMAKE_SOURCE_DIR}/mavlink")
