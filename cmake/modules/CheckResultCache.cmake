# Reuses configure-check results (check_include_file, check_symbol_exists, check_type_size, ...)
# across fresh build trees. CMake's check commands skip a result variable that is already cached, so
# seeding the results an earlier configure measured with the same toolchain, flags, and salt skips
# their try_compile runs: about 650, mostly libarchive and SDL3, which dominate a fresh configure.
#
# CI sets QGC_CHECK_RESULT_CACHE_DIR inside the restored compiler cache and salts the fingerprint
# with platform pins, the runner image, and installed system packages. tools/configure.py
# (`just configure`) keeps a developer's results in .cache/configure-checks, salted alike, for
# `just rebuild` and further build directories; `just clean --cache` drops them.
#
# Result files are CMake scripts. Like ccache objects, they are trusted only within the cache
# scope that produced them.

include_guard(GLOBAL)

set(QGC_CHECK_RESULT_CACHE_DIR
    ""
    CACHE PATH "Directory of configure-check results reused by fresh configures; empty disables reuse"
)
set(QGC_CHECK_RESULT_CACHE_SALT
    ""
    CACHE STRING "Extra fingerprint input for reused configure-check results, such as dependency versions"
)
set(QGC_CHECK_RESULT_CACHE_DEPENDENCIES
    ""
    CACHE STRING "Dependency fingerprint for checks outside individually cached groups"
)
mark_as_advanced(QGC_CHECK_RESULT_CACHE_DIR QGC_CHECK_RESULT_CACHE_SALT QGC_CHECK_RESULT_CACHE_DEPENDENCIES)

set(_qgc_check_result_cache_schema 3)
# Saving prunes result files that no configure has used for this many days.
set(_qgc_check_result_cache_max_age_days 30)
# Help strings that CMake's Check* modules give the result variables they cache.
string(CONCAT _qgc_check_result_help_regex "^(Have (include|includes|function|symbol|library|variable|" "correct prototype for) |Test |Result of TEST_BIG_ENDIAN$)")

# The toolchain, flags and policies, common to every group. Each group adds the files and options that
# decide its own checks.
function(_qgc_check_result_cache_fingerprint out_var)
    set(_configs ${CMAKE_BUILD_TYPE} ${CMAKE_CONFIGURATION_TYPES} ${CMAKE_TRY_COMPILE_CONFIGURATION})
    list(TRANSFORM _configs TOUPPER)
    list(REMOVE_DUPLICATES _configs)

    set(_vars
        CMAKE_SYSTEM_NAME
        CMAKE_SYSTEM_VERSION
        CMAKE_SYSTEM_PROCESSOR
        CMAKE_CROSSCOMPILING
        CMAKE_SYSROOT
        CMAKE_OSX_SYSROOT
        CMAKE_OSX_ARCHITECTURES
        CMAKE_OSX_DEPLOYMENT_TARGET
        ANDROID_ABI
        ANDROID_PLATFORM
        CMAKE_BUILD_TYPE
        CMAKE_CONFIGURATION_TYPES
        CMAKE_TRY_COMPILE_CONFIGURATION
        CMAKE_TRY_COMPILE_TARGET_TYPE
        CMAKE_POSITION_INDEPENDENT_CODE
        CMAKE_MSVC_RUNTIME_LIBRARY
        CMAKE_LINKER_TYPE
        BUILD_SHARED_LIBS
        CMAKE_REQUIRED_FLAGS
        CMAKE_REQUIRED_DEFINITIONS
        CMAKE_REQUIRED_INCLUDES
        CMAKE_REQUIRED_LINK_OPTIONS
        CMAKE_REQUIRED_LIBRARIES
    )
    foreach(_kind IN ITEMS EXE SHARED MODULE STATIC)
        list(APPEND _vars CMAKE_${_kind}_LINKER_FLAGS)
        foreach(_config IN LISTS _configs)
            list(APPEND _vars CMAKE_${_kind}_LINKER_FLAGS_${_config})
        endforeach()
    endforeach()

    get_property(_languages GLOBAL PROPERTY ENABLED_LANGUAGES)
    list(SORT _languages)
    foreach(_lang IN LISTS _languages)
        foreach(
            _suffix IN
            ITEMS
                COMPILER
                COMPILER_ID
                COMPILER_VERSION
                COMPILER_TARGET
                FLAGS
                STANDARD
                EXTENSIONS
        )
            list(APPEND _vars CMAKE_${_lang}_${_suffix})
        endforeach()
        foreach(_config IN LISTS _configs)
            list(APPEND _vars CMAKE_${_lang}_FLAGS_${_config})
        endforeach()
    endforeach()

    # The policies that the root CMakeLists.txt sets for every dependency change how checks run.
    get_cmake_property(_policy_vars VARIABLES)
    list(FILTER _policy_vars INCLUDE REGEX "^CMAKE_POLICY_(DEFAULT_CMP|VERSION_MINIMUM)")
    list(SORT _policy_vars)
    list(APPEND _vars ${_policy_vars})

    set(_inputs "schema=${_qgc_check_result_cache_schema}" "salt=${QGC_CHECK_RESULT_CACHE_SALT}" "cmake=${CMAKE_VERSION}"
                "generator=${CMAKE_GENERATOR}|${CMAKE_GENERATOR_PLATFORM}|${CMAKE_GENERATOR_TOOLSET}"
    )
    foreach(_var IN LISTS _vars)
        list(APPEND _inputs "${_var}=${${_var}}")
    endforeach()
    string(JOIN "\n" _text ${_inputs})
    string(SHA256 _hash "${_text}")
    set(${out_var}
        "${_hash}"
        PARENT_SCOPE
    )
endfunction()

# Lists "<name>=<value>" for the cache variables whose name matches the regex, sorted by name.
function(_qgc_check_group_options out_var regex)
    get_cmake_property(_names CACHE_VARIABLES)
    list(FILTER _names INCLUDE REGEX "${regex}")
    list(SORT _names)
    set(_options)
    foreach(_name IN LISTS _names)
        list(APPEND _options "${_name}=${${_name}}")
    endforeach()
    set(${out_var}
        "${_options}"
        PARENT_SCOPE
    )
endfunction()

# The switches that may decide a check outside the named groups: every QGC_ one, so that a new option is safe
# without being listed, except those that only change what a build reports.
function(_qgc_project_check_options out_var)
    set(_reporting QGC_ENABLE_CLANG_TIDY QGC_LINK_REPORT QGC_TIME_TRACE QGC_VERBOSE_CONFIGURE)
    _qgc_check_group_options(_options "^QGC_")
    set(_switches)
    foreach(_option IN LISTS _options)
        string(REGEX REPLACE "=.*" "" _name "${_option}")
        get_property(
            _type
            CACHE "${_name}"
            PROPERTY TYPE
        )
        if(_type STREQUAL "BOOL" AND NOT _name IN_LIST _reporting)
            list(APPEND _switches "${_option}")
        endif()
    endforeach()
    set(${out_var}
        "${_switches}"
        PARENT_SCOPE
    )
endfunction()

# Called first by a result file: later _qgc_check_result calls apply only for the expected fingerprint.
function(_qgc_check_results_begin fingerprint)
    set(_qgc_check_results_accepted
        FALSE
        PARENT_SCOPE
    )
    if(fingerprint STREQUAL _qgc_check_results_expected)
        set(_qgc_check_results_accepted
            TRUE
            PARENT_SCOPE
        )
    endif()
endfunction()

# Seeds one result unless the variable is already cached (for example, set with -D).
function(_qgc_check_result name value help)
    if(NOT _qgc_check_results_accepted OR DEFINED CACHE{${name}})
        return()
    endif()
    set(${name}
        "${value}"
        CACHE INTERNAL "${help}"
    )
    math(EXPR _seeded "${_qgc_check_results_seeded} + 1")
    set(_qgc_check_results_seeded
        "${_seeded}"
        PARENT_SCOPE
    )
endfunction()

# An existing build tree has already cached the checks without recording which dependency
# measured them. Only fresh trees can safely attribute the results to individual groups.
function(qgc_restore_check_results)
    if(NOT QGC_CHECK_RESULT_CACHE_DIR OR DEFINED CMAKE_CACHEFILE_DIR)
        return()
    endif()

    _qgc_check_result_cache_fingerprint(_base)
    set_property(GLOBAL PROPERTY _QGC_CHECK_BASE "${_base}")
    _qgc_project_check_options(_options)
    _qgc_restore_check_group(project "${QGC_CHECK_RESULT_CACHE_DEPENDENCIES};${_options}")
    cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _qgc_save_check_results)
endfunction()

# qgc_begin_check_group(<name> FILES <file>... [OPTIONS <regex>])
#
# Begins a group keyed by what controls its checks: the CMake files and patches in FILES, and the cache variables whose
# names match OPTIONS. Those are the options that the files read or that someone may set for the dependency with -D.
# FILES comes first, with quoted paths: tools/qgc_tools/configure_inputs.py reads them from here to leave these files out
# of QGC_CHECK_RESULT_CACHE_DEPENDENCIES.
function(qgc_begin_check_group name)
    get_property(_base GLOBAL PROPERTY _QGC_CHECK_BASE)
    if(NOT _base)
        return()
    endif()
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "OPTIONS" "FILES")
    if(NOT name MATCHES "^[A-Za-z0-9_]+$"
       OR NOT ARG_FILES
       OR ARG_UNPARSED_ARGUMENTS
       OR name STREQUAL "project"
    )
        message(FATAL_ERROR "qgc_begin_check_group requires a name and dependency input FILES")
    endif()
    set(_inputs)
    if(ARG_OPTIONS)
        _qgc_check_group_options(_inputs "${ARG_OPTIONS}")
    endif()
    foreach(_path IN LISTS ARG_FILES)
        file(SHA256 "${_path}" _hash)
        list(APPEND _inputs "${_hash}")
    endforeach()
    _qgc_restore_check_group("${name}" "${_inputs}")
endfunction()

# Snapshot cache names before seeding so pre-existing checks and explicit -D values stay
# with their original owner. A check name used by several packages belongs to the first.
function(_qgc_restore_check_group name inputs)
    get_property(_base GLOBAL PROPERTY _QGC_CHECK_BASE)
    string(SHA256 _qgc_check_results_expected "${_base}|${name}|${inputs}")
    get_cmake_property(_before CACHE_VARIABLES)
    set_property(GLOBAL PROPERTY _QGC_CHECK_BEFORE_${name} "${_before}")
    set_property(GLOBAL PROPERTY _QGC_CHECK_KEY_${name} "${_qgc_check_results_expected}")
    set(_file "${QGC_CHECK_RESULT_CACHE_DIR}/${_qgc_check_results_expected}.cmake")

    if(NOT EXISTS "${_file}")
        message(STATUS "QGC: No saved configure-check results for ${name}")
        return()
    endif()

    set(_qgc_check_results_accepted FALSE)
    set(_qgc_check_results_seeded 0)
    # EVAL rather than include() keeps the shared file out of the build tree's regeneration inputs.
    file(READ "${_file}" _code)
    cmake_language(EVAL CODE "${_code}")
    if(NOT _qgc_check_results_accepted)
        message(STATUS "QGC: Ignoring configure-check results with a different fingerprint: ${_file}")
        return()
    endif()
    # Marks the file as used so pruning keeps it.
    file(TOUCH_NOCREATE "${_file}")
    message(STATUS "QGC: Reused ${_qgc_check_results_seeded} configure-check results for ${name} from ${_file}")
endfunction()

# Record only entries introduced by this group, including those it restored.
function(qgc_end_check_group name)
    get_property(_base GLOBAL PROPERTY _QGC_CHECK_BASE)
    if(NOT _base)
        return()
    endif()
    get_property(_before GLOBAL PROPERTY _QGC_CHECK_BEFORE_${name})
    if(NOT _before)
        message(FATAL_ERROR "Missing qgc_begin_check_group for ${name}")
    endif()
    get_cmake_property(_added CACHE_VARIABLES)
    list(REMOVE_ITEM _added ${_before})
    set_property(GLOBAL PROPERTY _QGC_CHECK_BEFORE_${name})
    set_property(GLOBAL APPEND PROPERTY _QGC_CHECK_GROUPS "${name}")
    set_property(GLOBAL PROPERTY _QGC_CHECK_ADDED_${name} "${_added}")
endfunction()

# Returns the sorted names of the cached check results worth reusing.
function(_qgc_collect_check_results out_var)
    set(_vars ${ARGN})
    list(SORT _vars)
    set(_results)
    foreach(_var IN LISTS _vars)
        get_property(
            _type
            CACHE "${_var}"
            PROPERTY TYPE
        )
        if(NOT _type STREQUAL "INTERNAL")
            continue()
        endif()
        get_property(
            _help
            CACHE "${_var}"
            PROPERTY HELPSTRING
        )
        if(_help MATCHES "${_qgc_check_result_help_regex}")
            list(APPEND _results "${_var}")
        elseif(_help MATCHES "^CHECK_TYPE_SIZE: ")
            # A size of 0 marks a multi-architecture build whose sizes differ; the per-architecture
            # map stays in the build tree, so that check must run again. check_type_size skips only
            # when its result variable (HAVE_<var> by default) is cached too.
            if("$CACHE{${_var}}" STREQUAL "0")
                continue()
            endif()
            list(APPEND _results "${_var}")
            get_property(
                _have_help
                CACHE "HAVE_${_var}"
                PROPERTY HELPSTRING
            )
            if(_have_help STREQUAL "Result of TRY_COMPILE" AND "HAVE_${_var}" IN_LIST _vars)
                list(APPEND _results "HAVE_${_var}")
            endif()
        endif()
    endforeach()
    set(${out_var}
        "${_results}"
        PARENT_SCOPE
    )
endfunction()

# Renders the named results as the script qgc_restore_check_results evaluates.
function(_qgc_format_check_results out_content out_count fingerprint)
    set(_content "# Configure-check results saved by cmake/modules/CheckResultCache.cmake.\n")
    string(APPEND _content "_qgc_check_results_begin([==[${fingerprint}]==])\n")
    set(_count 0)
    foreach(_var IN LISTS ARGN)
        set(_value "$CACHE{${_var}}")
        get_property(
            _help
            CACHE "${_var}"
            PROPERTY HELPSTRING
        )
        # Bracket arguments are literal; skip the rare entry they cannot quote on one line.
        set(_quotable TRUE)
        foreach(_field IN ITEMS _var _value _help)
            string(FIND "${${_field}}" "]=" _bracket)
            string(FIND "${${_field}}" "\n" _newline)
            if(_bracket GREATER -1 OR _newline GREATER -1)
                set(_quotable FALSE)
            endif()
        endforeach()
        if(_quotable)
            string(APPEND _content "_qgc_check_result([==[${_var}]==] [==[${_value}]==] [==[${_help}]==])\n")
            math(EXPR _count "${_count} + 1")
        endif()
    endforeach()
    set(${out_content}
        "${_content}"
        PARENT_SCOPE
    )
    set(${out_count}
        "${_count}"
        PARENT_SCOPE
    )
endfunction()

# Removes result files in dir, other than keep, that no configure has used recently.
function(_qgc_prune_check_results dir keep)
    file(GLOB _saved "${dir}/*.cmake")
    string(TIMESTAMP _now "%s" UTC)
    math(EXPR _max_age "${_qgc_check_result_cache_max_age_days} * 86400")
    foreach(_other IN LISTS _saved)
        if(_other STREQUAL keep)
            continue()
        endif()
        file(TIMESTAMP "${_other}" _modified "%s" UTC)
        math(EXPR _age "${_now} - ${_modified}")
        if(_age GREATER _max_age)
            file(REMOVE "${_other}")
        endif()
    endforeach()
endfunction()

# Deferred to the end of a successful configure; a failed configure saves nothing.
function(_qgc_save_check_results)
    get_property(_groups GLOBAL PROPERTY _QGC_CHECK_GROUPS)
    get_property(_before GLOBAL PROPERTY _QGC_CHECK_BEFORE_project)
    get_cmake_property(_remaining CACHE_VARIABLES)
    list(REMOVE_ITEM _remaining ${_before})
    foreach(_name IN LISTS _groups)
        get_property(_added GLOBAL PROPERTY _QGC_CHECK_ADDED_${_name})
        list(REMOVE_ITEM _remaining ${_added})
        _qgc_write_check_results("${_name}" ${_added})
    endforeach()
    _qgc_write_check_results(project ${_remaining})
endfunction()

# Publish a complete result file atomically. Multiple build trees can share the same cache.
function(_qgc_write_check_results name)
    get_property(_fingerprint GLOBAL PROPERTY _QGC_CHECK_KEY_${name})
    set(_file "${QGC_CHECK_RESULT_CACHE_DIR}/${_fingerprint}.cmake")
    _qgc_collect_check_results(_results ${ARGN})
    _qgc_format_check_results(_content _count "${_fingerprint}" ${_results})

    set(_existing "")
    if(EXISTS "${_file}")
        file(READ "${_file}" _existing)
    endif()
    if(NOT _existing STREQUAL _content)
        string(RANDOM _suffix)
        file(WRITE "${_file}.${_suffix}.tmp" "${_content}")
        file(RENAME "${_file}.${_suffix}.tmp" "${_file}")
        message(STATUS "QGC: Saved ${_count} configure-check results for ${name} to ${_file}")
    endif()

    get_filename_component(_dir "${_file}" DIRECTORY)
    _qgc_prune_check_results("${_dir}" "${_file}")
endfunction()
