include_guard(GLOBAL)

# A fresh build directory has an empty PREVIOUS value.
if(POLICY CMP0174)
    cmake_policy(SET CMP0174 NEW)
endif()

# qgc_set_cache_default(<var> <default> <doc> [PREVIOUS <value>])
# Like set(<var> <default> CACHE STRING <doc>), but in an existing build directory a <var> that still has the previous
# default moves to the new one. Any other value is an override and stays. PREVIOUS is the default to assume for a
# build directory that has no record of one yet.
function(qgc_set_cache_default var default doc)
    cmake_parse_arguments(PARSE_ARGV 3 ARG "" "PREVIOUS" "")
    if(ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "qgc_set_cache_default: unknown arguments: ${ARG_UNPARSED_ARGUMENTS}")
    endif()

    set(_record "_${var}_DEFAULT")
    if(DEFINED ${_record})
        set(ARG_PREVIOUS "${${_record}}")
    endif()

    if(NOT DEFINED ${var})
        set(${var}
            "${default}"
            CACHE STRING "${doc}"
        )
    elseif("${${var}}" STREQUAL "${ARG_PREVIOUS}")
        set(${var}
            "${default}"
            CACHE STRING "${doc}" FORCE
        )
    endif()

    set(${_record}
        "${default}"
        CACHE INTERNAL "Default of ${var} when it was last configured" FORCE
    )
endfunction()

# qgc_set_config_default(<var> <config_var> <doc>)
# Defaults the cache variable <var> to <config_var>, a value read by qgc_config_get_value(). A build directory that has
# the default follows a change to build-config.json; an override stays.
function(qgc_set_config_default var config_var doc)
    qgc_set_cache_default(${var} "${${config_var}}" "${doc}" PREVIOUS "${${config_var}_PREVIOUS}")
endfunction()
