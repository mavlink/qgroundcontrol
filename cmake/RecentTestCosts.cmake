# CTest schedules high-cost suites first and averages each new time with all previous runs.
# Give the latest run half the weight. Keep this history local to the build configuration
# and seed the first run from CTest's own estimates without carrying over their sample counts.
set(_history "${COST_FILE}")
set(_weight 1)
if(NOT EXISTS "${_history}")
    cmake_path(GET COST_FILE PARENT_PATH _directory)
    set(_history "${_directory}/CTestCostData.txt")
    if(NOT EXISTS "${_history}")
        return()
    endif()
    set(_weight 0)
endif()

file(READ "${_history}" _data)
# Rows are "name runs seconds". Leave the list of previous failures after --- intact.
string(FIND "${_data}" "---\n" _separator)
if(_separator GREATER_EQUAL 0)
    string(SUBSTRING "${_data}" 0 ${_separator} _costs)
    string(SUBSTRING "${_data}" ${_separator} -1 _failures)
    string(REGEX REPLACE " ([1-9][0-9]*) " " ${_weight} " _costs "${_costs}")
    file(WRITE "${COST_FILE}" "${_costs}${_failures}")
endif()
