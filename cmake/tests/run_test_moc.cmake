cmake_minimum_required(VERSION 3.25)

# Only the subdirectory's source list changes. Editing an existing C++ file would mask the missing dependency.
foreach(_required IN ITEMS QGC_MODULE_DIR WORK_DIR Qt6_DIR NINJA COMPILER)
    if(NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
        message(FATAL_ERROR "${_required} is required")
    endif()
endforeach()

include("${QGC_MODULE_DIR}/Helpers.cmake")
set(_source "${WORK_DIR}/src")
set(_build "${WORK_DIR}/build")
file(MAKE_DIRECTORY "${_source}/suites")
string(
    CONFIGURE
        [=[
cmake_minimum_required(VERSION 3.25)
project(TestMoc LANGUAGES CXX)
find_package(Qt6 REQUIRED COMPONENTS Core)
set(QGC_BUILD_TESTING ON)
add_executable(TestMoc main.cc)
include("@QGC_MODULE_DIR@/Helpers.cmake")
include("@QGC_MODULE_DIR@/QGCTest.cmake")
add_library(Suites OBJECT First.h)
set_target_properties(Suites PROPERTIES AUTOMOC ON)
target_link_libraries(Suites PUBLIC Qt6::Core)
target_link_libraries(TestMoc PRIVATE Suites)
add_subdirectory(suites)
qgc_track_test_moc_sources(Suites)
]=]
        _project
    @ONLY
)
_qgc_write_if_changed("${_source}/CMakeLists.txt" "${_project}")
_qgc_write_if_changed("${_source}/main.cc" "int main() { return 0; }\n")
foreach(_name IN ITEMS First Second)
    _qgc_write_if_changed("${_source}/${_name}.h" "#include <QObject>\nclass ${_name} : public QObject {\n    Q_OBJECT\n};\n")
endforeach()
_qgc_write_if_changed("${_source}/Second.cc" "#include \"Second.h\"\nSecond second;\n")

# Rebuild in place and check the generated moc includes after a suite is added or removed.
function(_check_suites extra)
    if(extra)
        set(_registration "target_sources(Suites PRIVATE ../Second.cc ../Second.h)")
    else()
        set(_registration "")
    endif()
    _qgc_write_if_changed("${_source}/suites/CMakeLists.txt" "${_registration}\n")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -G Ninja -S "${_source}" -B "${_build}" "-DCMAKE_MAKE_PROGRAM=${NINJA}" "-DQt6_DIR=${Qt6_DIR}" "-DCMAKE_CXX_COMPILER=${COMPILER}"
                COMMAND_ERROR_IS_FATAL ANY
    )
    execute_process(COMMAND "${CMAKE_COMMAND}" --build "${_build}" --parallel 2 COMMAND_ERROR_IS_FATAL ANY)
    file(READ "${_build}/Suites_autogen/mocs_compilation.cpp" _sources)
    if(NOT _sources MATCHES "moc_First"
       OR (extra AND NOT _sources MATCHES "moc_Second")
       OR (NOT extra AND _sources MATCHES "moc_Second")
    )
        message(FATAL_ERROR "Incorrect AUTOMOC sources with extra suite ${extra}: ${_sources}")
    endif()
endfunction()

_check_suites(OFF)
_check_suites(ON)
file(TIMESTAMP "${_build}/SuitesMocSources.h" _before "%s.%f" UTC)
_check_suites(ON)
file(TIMESTAMP "${_build}/SuitesMocSources.h" _after "%s.%f" UTC)
if(NOT _before STREQUAL _after)
    message(FATAL_ERROR "Reconfiguring the same suites rewrote the AUTOMOC input")
endif()
_check_suites(OFF)
