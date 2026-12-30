# ============================================================================
# Compression Fuzzing Standalone
# QGCCompression with every optional format, its fuzz smoke test and, with Clang and QGC_COMPRESSION_LIBFUZZER, its
# libFuzzer harnesses, without the application. ClusterFuzzLite builds this (.clusterfuzzlite/build.py):
#   cmake -S test/Utilities/Compression/Fuzz/Standalone -B <build> [-DQGC_COMPRESSION_LIBFUZZER=ON]
# ============================================================================

cmake_minimum_required(VERSION 3.28)
project(QGCCompressionStandalone LANGUAGES C CXX)
enable_testing()

get_filename_component(QGC_SOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../.." ABSOLUTE)
list(APPEND CMAKE_MODULE_PATH "${QGC_SOURCE_ROOT}/cmake" "${QGC_SOURCE_ROOT}/cmake/modules")
file(READ "${QGC_SOURCE_ROOT}/.github/build-config.json" _qgc_build_config)
string(JSON _qgc_qt_minimum_version GET "${_qgc_build_config}" qt minimum_version)

find_package(Qt6 ${_qgc_qt_minimum_version} REQUIRED COMPONENTS Core Concurrent)
qt_standard_project_setup()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

include(CompilerWarnings)
include(CheckResultCache)
include(CPM)
include(Helpers)

foreach(_format IN ITEMS 7ZIP BZIP2 LZ4 LZMA TAR ZSTD)
    option(QGC_ENABLE_${_format} "Read this optional format" ON)
endforeach()

# xz refuses sanitizer flags in CFLAGS, which ClusterFuzzLite sets, with the sandbox of its command-line tools
set(XZ_SANDBOX
    no
    CACHE STRING "Sandboxing of the xz tools"
)

# The libraries link themselves to the core and check the application, which are not built here
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/application.cc" "")
foreach(_target IN ITEMS QGCCore ${PROJECT_NAME})
    add_library(${_target} STATIC EXCLUDE_FROM_ALL "${CMAKE_CURRENT_BINARY_DIR}/application.cc")
endforeach()

foreach(directory Logging/Category Concurrency FileSystem Compression)
    string(REPLACE "/" "" _qgc_binary_directory "${directory}")
    add_subdirectory("${QGC_SOURCE_ROOT}/src/Utilities/${directory}" "qgc/${_qgc_binary_directory}")
endforeach()

add_subdirectory(.. Fuzz)
