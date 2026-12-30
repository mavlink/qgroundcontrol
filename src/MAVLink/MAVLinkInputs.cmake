# Runs inside the MAVLink project, through CMAKE_PROJECT_mavlink_INCLUDE. MAVLink's command that generates the C headers
# depends on the dialect's own XML file only. This makes it depend on every file it reads, the included XML files and
# the generator too, and removes the old headers first, as it leaves behind those of messages and dialects that are gone.

cmake_policy(SET CMP0116 NEW)

set(_inputs_script "${CMAKE_SOURCE_DIR}/tools/generators/mavlink_inputs.py")
set(_inputs_stamp "${CMAKE_CURRENT_BINARY_DIR}/mavlink-inputs.stamp")
add_custom_command(
    OUTPUT "${_inputs_stamp}"
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "${CMAKE_CURRENT_BINARY_DIR}/include/mavlink"
    COMMAND Python3::Interpreter "${_inputs_script}" "${CMAKE_CURRENT_SOURCE_DIR}" "${QGC_MAVLINK_DIALECT}" "${_inputs_stamp}"
    DEPENDS "${_inputs_script}" "${CMAKE_SOURCE_DIR}/tools/generators/mavlink_instance_fields.py" "${CMAKE_SOURCE_DIR}/tools/common/xml.py"
    DEPFILE "${_inputs_stamp}.d"
    COMMENT "Listing the MAVLink generator's inputs"
    VERBATIM
)
# The command to extend exists only at the end of the MAVLink project.
cmake_language(
    DEFER
    CALL
    add_custom_command
    OUTPUT
    "${CMAKE_CURRENT_BINARY_DIR}/include/mavlink/${QGC_MAVLINK_DIALECT}/mavlink.h"
    APPEND
    DEPENDS
    "${_inputs_stamp}"
)
