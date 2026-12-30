cmake_minimum_required(VERSION 3.25)

# After an edit to an included XML file or to the generator, or a change of dialect, an incremental build of MAVLink's C
# headers has the same files as a clean one.

include("${CMAKE_CURRENT_LIST_DIR}/_assert.cmake")

foreach(_required IN ITEMS QGC_SOURCE_DIR MAVLINK_SOURCE_DIR PYTHON FIXTURE_SOURCE_DIR WORK_DIR)
    if(NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
        message(FATAL_ERROR "${_required} is required")
    endif()
endforeach()

# The space checks the escaping in the depfile.
file(REMOVE_RECURSE "${WORK_DIR}")
set(_source "${WORK_DIR}/source tree")
set(_mavlink "${_source}/mavlink")
set(_xml_dir "${_mavlink}/message_definitions/v1.0")
file(COPY "${FIXTURE_SOURCE_DIR}/CMakeLists.txt" DESTINATION "${_source}")
file(COPY "${QGC_SOURCE_DIR}/tools/generators" "${QGC_SOURCE_DIR}/tools/common" "${QGC_SOURCE_DIR}/tools/_bootstrap.py" DESTINATION "${_source}/tools")
file(COPY "${MAVLINK_SOURCE_DIR}/CMakeLists.txt" "${MAVLINK_SOURCE_DIR}/MAVLinkConfig.cmake.in" DESTINATION "${_mavlink}")
file(COPY "${MAVLINK_SOURCE_DIR}/pymavlink/__init__.py" DESTINATION "${_mavlink}/pymavlink")
file(COPY "${MAVLINK_SOURCE_DIR}/pymavlink/tools/mavgen.py" DESTINATION "${_mavlink}/pymavlink/tools")
file(GLOB _generator "${MAVLINK_SOURCE_DIR}/pymavlink/generator/*.py" "${MAVLINK_SOURCE_DIR}/pymavlink/generator/*.xsd")
file(COPY ${_generator} "${MAVLINK_SOURCE_DIR}/pymavlink/generator/C" DESTINATION "${_mavlink}/pymavlink/generator")

file(
    WRITE "${_xml_dir}/base.xml"
    [=[<?xml version="1.0"?>
<mavlink>
  <version>3</version>
  <enums>
    <enum name="BASE_KIND">
      <entry value="0" name="BASE_KIND_FIRST"><description>First</description></entry>
    </enum>
  </enums>
  <messages>
    <message id="1" name="BASE"><description>Base</description><field type="uint8_t" name="id" instance="true">ID</field></message>
    <message id="2" name="REMOVED"><description>Removed</description><field type="uint8_t" name="id">ID</field></message>
  </messages>
</mavlink>
]=]
)
file(WRITE "${_xml_dir}/top.xml" "<?xml version=\"1.0\"?>\n<mavlink>\n  <include>base.xml</include>\n  <messages>\n  </messages>\n</mavlink>\n")

# Builds the headers of <dialect> in <build_dir> and returns their listing with hashes.
function(_qgc_generate out_var build_dir dialect)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${_source}" -B "${build_dir}" "-DQGC_SOURCE_DIR=${QGC_SOURCE_DIR}" "-DPython_EXECUTABLE=${PYTHON}" "-DQGC_MAVLINK_DIALECT=${dialect}"
        OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY
    )
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${build_dir}" OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
    set(_include "${build_dir}/mavlink/include/mavlink")
    file(
        GLOB_RECURSE _headers
        RELATIVE "${_include}"
        "${_include}/*"
    )
    set(_listing "")
    foreach(_header IN LISTS _headers)
        file(SHA256 "${_include}/${_header}" _sha256)
        string(APPEND _listing "${_header} ${_sha256}\n")
    endforeach()
    set(${out_var}
        "${_listing}"
        PARENT_SCOPE
    )
endfunction()

# Checks that the headers changed since the last call and are those of a clean build.
function(_qgc_expect_like_clean label dialect)
    _qgc_generate(_incremental "${WORK_DIR}/incremental" ${dialect})
    file(REMOVE_RECURSE "${WORK_DIR}/clean")
    _qgc_generate(_clean "${WORK_DIR}/clean" ${dialect})
    qgc_test_assert_streq("${label}" "${_clean}" "${_incremental}")
    if("${_incremental}" STREQUAL "${_previous}")
        message(FATAL_ERROR "${label}: the edit did not change the headers")
    endif()
    set(_previous
        "${_incremental}"
        PARENT_SCOPE
    )
endfunction()

# Replaces text in a file, in a later second than the last build for the sake of Make.
function(_qgc_replace file old new)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 1.1)
    file(READ "${file}" _content)
    string(REPLACE "${old}" "${new}" _edited "${_content}")
    if(_edited STREQUAL _content)
        message(FATAL_ERROR "'${old}' not found in ${file}")
    endif()
    file(WRITE "${file}" "${_edited}")
endfunction()

set(_previous "")
_qgc_expect_like_clean("First build" top)
file(TIMESTAMP "${WORK_DIR}/incremental/mavlink/include/mavlink/top/mavlink.h" _built "%s.%f")
_qgc_generate(_unused "${WORK_DIR}/incremental" top)
file(TIMESTAMP "${WORK_DIR}/incremental/mavlink/include/mavlink/top/mavlink.h" _rebuilt "%s.%f")
qgc_test_assert_streq("Unchanged build" "${_built}" "${_rebuilt}")

_qgc_replace("${_xml_dir}/base.xml" "BASE_KIND_FIRST" "BASE_KIND_RENAMED")
_qgc_expect_like_clean("Enum in an included file" top)
_qgc_replace("${_xml_dir}/base.xml" "name=\"REMOVED\"" "name=\"ADDED\"")
_qgc_expect_like_clean("Renamed message in an included file" top)
_qgc_replace("${_mavlink}/pymavlink/generator/mavgen_c.py" "#define MAVLINK_WIRE_PROTOCOL_VERSION" "#define MAVLINK_TEST 1\n#define MAVLINK_WIRE_PROTOCOL_VERSION")
_qgc_expect_like_clean("Generator" top)
_qgc_expect_like_clean("Dialect" base)
