include_guard(GLOBAL)
include(InstalledHeaders)

# Generate out of tree. FFmpeg's configure writes files even when only installing headers.
function(_qgc_build_ffmpeg_headers output)
    CPMAddPackage(
        NAME ffmpeg_source
        URL "https://github.com/FFmpeg/FFmpeg/archive/refs/tags/${QGC_FFMPEG_TAG}.tar.gz"
        URL_HASH "SHA256=${QGC_FFMPEG_SOURCE_SHA256}"
        DOWNLOAD_ONLY YES
    )
    qgc_require_cpm_added(ffmpeg_source)

    set(_ffmpeg_header_build "${CMAKE_BINARY_DIR}/ffmpeg-${QGC_FFMPEG_TAG}-headers-build")
    file(REMOVE_RECURSE "${_ffmpeg_header_build}")
    file(MAKE_DIRECTORY "${_ffmpeg_header_build}")
    message(STATUS "QGC: Generating the FFmpeg ${QGC_FFMPEG_TAG} headers")
    execute_process(
        COMMAND "${QGC_FFMPEG_SH}" "${ffmpeg_source_SOURCE_DIR}/configure" "--prefix=${output}" ${_ffmpeg_target} --disable-programs --disable-doc --disable-avdevice
                --disable-avfilter --disable-autodetect --enable-shared --disable-static
        WORKING_DIRECTORY "${_ffmpeg_header_build}"
        RESULT_VARIABLE _ffmpeg_result
        OUTPUT_FILE "${_ffmpeg_header_build}/configure.log"
        ERROR_FILE "${_ffmpeg_header_build}/configure.log"
    )
    if(_ffmpeg_result EQUAL 0)
        execute_process(
            COMMAND "${QGC_FFMPEG_MAKE}" install-headers
            WORKING_DIRECTORY "${_ffmpeg_header_build}"
            RESULT_VARIABLE _ffmpeg_result
            OUTPUT_FILE "${_ffmpeg_header_build}/install-headers.log"
            ERROR_FILE "${_ffmpeg_header_build}/install-headers.log"
        )
    endif()
    if(NOT _ffmpeg_result EQUAL 0 OR NOT EXISTS "${output}/include/libavcodec/version_major.h")
        message(FATAL_ERROR "QGC: Generating the FFmpeg headers failed; see the logs in ${_ffmpeg_header_build}")
    endif()
    file(REMOVE_RECURSE "${_ffmpeg_header_build}")
endfunction()

# Install target headers in this build, reusing a verified copy when the toolchain and recipe match.
function(qgc_prepare_ffmpeg_headers prefix)
    if(ANDROID)
        # A cross build, with the NDK's compiler for the ABI: configure then runs nothing of what it compiles.
        set(_ffmpeg_target
            --enable-cross-compile
            --target-os=android
            "--arch=${CMAKE_SYSTEM_PROCESSOR}"
            "--cc=${CMAKE_C_COMPILER} --target=${CMAKE_C_COMPILER_TARGET}"
            "--ar=${CMAKE_AR}"
            "--nm=${CMAKE_NM}"
            "--ranlib=${CMAKE_RANLIB}"
            "--strip=${CMAKE_STRIP}"
            --disable-asm
        )
    else()
        set(_ffmpeg_target "--cc=${CMAKE_C_COMPILER}" --disable-x86asm)
    endif()
    # avconfig.h describes the target. The Qt library links and pkg-config files stay private to each build.
    file(SHA256 "${CMAKE_CURRENT_FUNCTION_LIST_FILE}" _recipe)
    string(SHA256 _key "${QGC_FFMPEG_SOURCE_SHA256}|${_recipe}|${CMAKE_SYSTEM_NAME}|${CMAKE_SYSTEM_PROCESSOR}|${CMAKE_C_COMPILER_VERSION}|${CMAKE_SYSROOT}|${_ffmpeg_target}")
    if(CPM_SOURCE_CACHE)
        set(_cache "${CPM_SOURCE_CACHE}/ffmpeg-headers/${_key}")
    else()
        set(_cache "${CMAKE_BINARY_DIR}/_deps/ffmpeg-headers/${_key}")
    endif()
    set(_include "${prefix}/include")
    if(EXISTS "${prefix}/headers.key")
        file(READ "${prefix}/headers.key" _previous)
        if(_previous STREQUAL _key)
            qgc_check_installed_headers(_valid "${_include}")
            if(_valid)
                return()
            endif()
        endif()
    endif()
    qgc_ensure_artifact("${_cache}" _qgc_build_ffmpeg_headers include/libavcodec/version_major.h include/libavformat/avformat.h include/libavutil/avconfig.h)
    file(REMOVE_RECURSE "${_include}")
    file(COPY "${_cache}/include" DESTINATION "${prefix}")
    qgc_record_installed_headers("${_include}")
    file(WRITE "${prefix}/headers.key" "${_key}")
endfunction()
