include_guard(GLOBAL)
include(Download)
include("${CMAKE_CURRENT_LIST_DIR}/BuildConfigReader.cmake")

# OpenSSL built from source for Android: .github/build-config.json pins the release and its source tarball. KDAB's
# package gives the patch it needs, and on Windows hosts, which cannot build it, the libraries.
qgc_config_read(QGC_ANDROID_OPENSSL_VERSION android openssl_version)
qgc_config_read(QGC_ANDROID_OPENSSL_SHA256 android openssl_sha256)

set(_android_openssl_rev b71f1470962019bd89534a2919f5925f93bc5779)
set(_android_openssl_hash SHA256=9277d62ecdb4809801e2c369e0a639c154e0d9137e8d60863b44bf07d16ed5b3)
if(CPM_SOURCE_CACHE)
    set(_android_openssl_dl_dir "${CPM_SOURCE_CACHE}/android_openssl")
else()
    set(_android_openssl_dl_dir "${CMAKE_BINARY_DIR}/_deps/android_openssl-dl")
endif()
qgc_resilient_download(
    FILENAME
    "android_openssl-${_android_openssl_rev}.zip"
    DESTINATION_DIR
    "${_android_openssl_dl_dir}"
    RESULT_VAR
    _android_openssl_archive
    URLS
    "https://github.com/KDAB/android_openssl/archive/${_android_openssl_rev}.zip"
    EXPECTED_HASH
    "${_android_openssl_hash}"
    LOG_TAG
    "Android OpenSSL"
)
CPMAddPackage(
    NAME android_openssl
    URL "${_android_openssl_archive}"
    URL_HASH "${_android_openssl_hash}"
)

qgc_require_cpm_added(android_openssl)

file(REMOVE_RECURSE "${android_openssl_SOURCE_DIR}/ssl_1.1" "${android_openssl_SOURCE_DIR}/no-asm/ssl_1.1" "${android_openssl_SOURCE_DIR}/ssl_1.patch")

# This build's ABI, and those that its sub-builds will use
set(_qgc_target_abis ${CMAKE_ANDROID_ARCH_ABI} ${QT_ANDROID_ABIS})
list(REMOVE_DUPLICATES _qgc_target_abis)

# KDAB's package holds the same two variants, for the same build types.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(_ossl_variant "no-asm")
    set(_ossl_bundled_root "${android_openssl_SOURCE_DIR}/no-asm/ssl_3")
else()
    set(_ossl_variant "asm")
    set(_ossl_bundled_root "${android_openssl_SOURCE_DIR}/ssl_3")
endif()

if(CMAKE_HOST_WIN32)
    message(
        WARNING "QGC: Windows build host — using KDAB's bundled OpenSSL (EOL 3.1). " "The published APK is built on the Linux host, which uses OpenSSL "
                "${QGC_ANDROID_OPENSSL_VERSION}; rebuild there for the updated library."
    )
    set(_ossl_lib_dir "${_ossl_bundled_root}/${CMAKE_ANDROID_ARCH_ABI}")
    set(_ossl_include_dir "${_ossl_bundled_root}/include")
else()
    if(CPM_SOURCE_CACHE)
        set(_ossl_cache_dir "${CPM_SOURCE_CACHE}")
    else()
        set(_ossl_cache_dir "${CMAKE_BINARY_DIR}/_deps")
    endif()
    set(_ossl_script "${CMAKE_CURRENT_LIST_DIR}/../../tools/setup/build_android_openssl.py")
    set(_ossl_patch "${android_openssl_SOURCE_DIR}/ssl_3.patch")
    file(SHA256 "${_ossl_script}" _ossl_script_hash)
    file(SHA256 "${_ossl_patch}" _ossl_patch_hash)
    file(STRINGS "${CMAKE_ANDROID_NDK}/source.properties" _ossl_ndk_revision REGEX "^Pkg\\.Revision")
    string(SHA256 _ossl_key "${QGC_ANDROID_OPENSSL_SHA256}|${_ossl_patch_hash}|${_ossl_script_hash}|${_ossl_ndk_revision}|${QGC_QT_ANDROID_MIN_SDK_VERSION}")
    string(SUBSTRING "${_ossl_key}" 0 12 _ossl_key)

    set(_ossl_arch_arm64-v8a arm64)
    set(_ossl_arch_armeabi-v7a arm)
    set(_ossl_arch_x86_64 x86_64)
    set(_ossl_arch_x86 x86)

    # Each ABI has its own directory, named after everything that decides what the build produces, so none can pass
    # for another version or ABI. The builder moves a directory into place only when it is complete.
    set(_ossl_missing_abis "")
    foreach(_abi IN LISTS _qgc_target_abis)
        if(NOT DEFINED _ossl_arch_${_abi})
            message(FATAL_ERROR "QGC: Unsupported Android ABI for OpenSSL: ${_abi}")
        endif()
        set(_ossl_dir_${_abi} "${_ossl_cache_dir}/openssl-android/${QGC_ANDROID_OPENSSL_VERSION}-${_abi}-${_ossl_variant}-${_ossl_key}")
        foreach(_ossl_file IN ITEMS libcrypto_3.so libssl_3.so include/openssl/opensslv.h)
            if(NOT EXISTS "${_ossl_dir_${_abi}}/${_ossl_file}")
                list(APPEND _ossl_missing_abis "${_abi}")
                break()
            endif()
        endforeach()
    endforeach()

    if(_ossl_missing_abis)
        set(_ossl_tag "openssl-${QGC_ANDROID_OPENSSL_VERSION}")
        qgc_resilient_download(
            FILENAME
            "${_ossl_tag}.tar.gz"
            DESTINATION_DIR
            "${_ossl_cache_dir}/openssl-src"
            RESULT_VAR
            _ossl_tarball
            URLS
            "https://github.com/openssl/openssl/releases/download/${_ossl_tag}/${_ossl_tag}.tar.gz"
            "https://www.openssl.org/source/${_ossl_tag}.tar.gz"
            EXPECTED_HASH
            "SHA256=${QGC_ANDROID_OPENSSL_SHA256}"
            LOG_TAG
            "Android OpenSSL"
        )
    endif()
    foreach(_abi IN LISTS _ossl_missing_abis)
        message(STATUS "QGC: Building OpenSSL ${QGC_ANDROID_OPENSSL_VERSION} ${_ossl_variant} for Android ${_abi} — first configure only, this is slow")
        execute_process(
            COMMAND
                "${Python3_EXECUTABLE}" "${_ossl_script}" --version "${QGC_ANDROID_OPENSSL_VERSION}" --tarball "${_ossl_tarball}" --ndk "${CMAKE_ANDROID_NDK}" --patch
                "${_ossl_patch}" --build-dir "${CMAKE_BINARY_DIR}/_deps/openssl-build" --api "${QGC_QT_ANDROID_MIN_SDK_VERSION}" --arch "${_ossl_arch_${_abi}}" --variant
                "${_ossl_variant}" --output "${_ossl_dir_${_abi}}"
            RESULT_VARIABLE _ossl_build_result
        )
        if(NOT _ossl_build_result EQUAL 0)
            message(
                FATAL_ERROR "QGC: OpenSSL ${QGC_ANDROID_OPENSSL_VERSION} Android build failed (exit ${_ossl_build_result}). " "Ensure perl and nasm (for x86 asm) are installed."
            )
        endif()
    endforeach()
    set(_ossl_lib_dir "${_ossl_dir_${CMAKE_ANDROID_ARCH_ABI}}")
    set(_ossl_include_dir "${_ossl_lib_dir}/include")
endif()

add_library(OpenSSL::Crypto SHARED IMPORTED)
set_target_properties(
    OpenSSL::Crypto
    PROPERTIES
        IMPORTED_LOCATION "${_ossl_lib_dir}/libcrypto_3.so"
        INTERFACE_INCLUDE_DIRECTORIES "${_ossl_include_dir}"
)
add_library(OpenSSL::SSL SHARED IMPORTED)
set_target_properties(
    OpenSSL::SSL
    PROPERTIES
        IMPORTED_LOCATION "${_ossl_lib_dir}/libssl_3.so"
        INTERFACE_INCLUDE_DIRECTORIES "${_ossl_include_dir}"
)

# Qt loads them by name at run time, so they must be in the APK whether or not QGC calls them.
set_property(
    TARGET ${CMAKE_PROJECT_NAME}
    APPEND
    PROPERTY QT_ANDROID_EXTRA_LIBS "${_ossl_lib_dir}/libcrypto_3.so" "${_ossl_lib_dir}/libssl_3.so"
)
target_link_libraries(
    ${CMAKE_PROJECT_NAME}
    PUBLIC
        OpenSSL::SSL
        OpenSSL::Crypto
)
message(STATUS "QGC: Android OpenSSL libraries added")
