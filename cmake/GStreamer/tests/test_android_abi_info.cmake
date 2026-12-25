cmake_minimum_required(VERSION 3.25)
# Each supported Android ABI maps to its cerbero SDK tree and link policy; an ABI without a cerbero SDK tree fails
# configure.
include("${CMAKE_CURRENT_LIST_DIR}/../../tests/_assert.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/../platform/Android.cmake")

# <ABI>|<cerbero dir>|<64-bit>
set(_cases "armeabi-v7a|armv7|FALSE" "arm64-v8a|arm64|TRUE" "x86|x86|FALSE" "x86_64|x86_64|TRUE")
foreach(_case IN LISTS _cases)
    qgc_test_split("${_case}" _abi _dir _64bit)
    _qgc_gst_android_abi_info(${_abi} _info)
    qgc_test_assert_streq("${_abi} dir" "${_dir}" "${_info_DIR}")
    qgc_test_assert_streq("${_abi} 64-bit" "${_64bit}" "${_info_64BIT}")
endforeach()

_qgc_gst_android_abi_info(mips _abi)
message(FATAL_ERROR "the mips ABI was unexpectedly accepted")
