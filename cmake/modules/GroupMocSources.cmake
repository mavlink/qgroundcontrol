cmake_minimum_required(VERSION 3.28)

include("${CMAKE_CURRENT_LIST_DIR}/../Helpers.cmake")

file(STRINGS "${AUTOGEN_DIR}/mocs_compilation.cpp" _lines)
foreach(_line IN LISTS _lines)
    if(_line MATCHES "^#include \"([^\"]+)\"$")
        set(_source "${CMAKE_MATCH_1}")
        cmake_path(GET _source FILENAME _name)
        if(_name STREQUAL "moc_MAVLinkEnumsQml.cpp")
            # The dialect's enums alone take longer to compile than a group of classes.
            set(_index 0)
        else()
            # Adding a class must not move later classes to different groups.
            string(SHA256 _hash "${_name}")
            string(SUBSTRING "${_hash}" 0 6 _prefix)
            math(EXPR _index "1 + 0x${_prefix} % ${GROUP_COUNT}")
        endif()
        # Ninja knows only the aggregate as an AUTOMOC output. A regenerated moc file can change
        # without changing the include list, so reflect its contents in its group's source.
        file(SHA256 "${AUTOGEN_DIR}/${_source}" _digest)
        string(APPEND _group_${_index} "${_line} // ${_digest}\n")
    elseif(NOT _line MATCHES "^(//|$)")
        # Preserve CMake's empty aggregate or any unfamiliar format intact.
        set(_group_0 "#include \"mocs_compilation.cpp\"\n")
        foreach(_index RANGE 1 ${GROUP_COUNT} 1)
            set(_group_${_index} "")
        endforeach()
        break()
    endif()
endforeach()

foreach(_index RANGE 0 ${GROUP_COUNT} 1)
    _qgc_write_if_changed("${AUTOGEN_DIR}/mocs_compilation_${_index}.cpp" "${_group_${_index}}")
endforeach()
