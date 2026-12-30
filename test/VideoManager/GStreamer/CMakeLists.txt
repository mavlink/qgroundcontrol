# QGC tests add sources to QGCUnitTests (test/Vehicle/, test/MissionManager/); keep these tests on the
# same target.

target_sources(
    QGCUnitTests
    PRIVATE
        GStreamerTestBase.cc
        GStreamerTestBase.h
        GStreamerTestHelpers.cc
        GStreamerTestHelpers.h
        HwBuffers/GstHwImageReadback.h
        Pipeline/GstVideoReceiverTestBase.cc
        Pipeline/GstVideoReceiverTestBase.h
        Sink/gstqgc/GstQgcTestSupport.cc
        Sink/gstqgc/GstQgcTestSupport.h
)

# As src/VideoManager/GStreamer does for the application
qgc_gst_layout_get(LIB_PATH _qgc_gst_lib_path)
if(MACOS AND _qgc_gst_lib_path)
    set_property(
        TARGET QGCUnitTests
        APPEND
        PROPERTY BUILD_RPATH "${_qgc_gst_lib_path}"
    )
endif()

if(QGC_ENABLE_TSAN AND LINUX)
    target_sources(
        QGCUnitTests
        PRIVATE
            GLibLocksForTsan.cc
    )
endif()

# Sink/ makes "gstqgc/GstQgcTestSupport.h" resolve the way the sources include the sink's headers
# ("gstqgc/GstQgcSinkPolicy.h"). The tests look into the GPU paths, whose folders only the GStreamer library has on its
# include path.
set(_qgc_gst_hwbuffers_dir "${CMAKE_SOURCE_DIR}/src/VideoManager/GStreamer/HwBuffers")
target_include_directories(
    QGCUnitTests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/Sink
        ${_qgc_gst_hwbuffers_dir}/common
        ${_qgc_gst_hwbuffers_dir}/dmabuf
        ${_qgc_gst_hwbuffers_dir}/gl
        ${_qgc_gst_hwbuffers_dir}/d3d
        ${_qgc_gst_hwbuffers_dir}/apple
        ${_qgc_gst_hwbuffers_dir}/android
)

# The encoded stream the tests send instead of encoding their own (GstTest::FixtureRtpSender), made by
# src/VideoManager/GStreamer/SelfTest/Media/generate.sh. The other two streams of that directory are the app's
# self-test samples, which the tests read from the app's resources.
set(_qgc_gst_test_media "${CMAKE_SOURCE_DIR}/src/VideoManager/GStreamer/SelfTest/Media")
qt_add_resources(
    QGCUnitTests "GStreamerTestMedia_res"
    PREFIX "/unittest/video"
    BASE "${_qgc_gst_test_media}"
    FILES
        "${_qgc_gst_test_media}/h264_320x240.h264"
)

# Pipeline-free cases run in the Unit pass; classes that play pipelines, open sockets or use the GPU are Integration, so
# a crash in a GPU path only takes down its own class.
add_qgc_test_suites(
    Runtime/GStreamerEnvironmentTest
    Runtime/GStreamerInitTest
    Runtime/GStreamerTest
    HwBuffers/GstHwBuffersTest
    Sink/GstQgcSinkControllerTest
    Sink/gstqgc/GstQgcSinkTest
    Sink/gstqgc/GstQgcVideoFormatsTest
    Source/GstSourceFactoryTest
    Pipeline/GstVideoReceiverComponentsTest
    LIGHTWEIGHT Source/RtpPacketCounterTest
    LABELS Unit
)
add_qgc_test_suites(
    Runtime/GStreamerHelpersTest
    Pipeline/GstAudioBranchTest
    Sink/gstqgc/GstQgcSinkPipelineTest
    Pipeline/GstRecordingSinkTest
    SelfTest/GstSelfTestPipelineTest
    Source/GstSourceFactoryStreamTest
    Pipeline/GstVideoReceiverReconnectTest
    Pipeline/GstVideoReceiverStatsTest
    LABELS Integration
)
add_qgc_test_suites(HwBuffers/gl/GstHwBuffersGlTest LABELS Integration GPU)
# The live rows encode and decode 720p concurrently. Budget one CPU per shard so the display
# queue can keep up with a sender that cannot receive keyframe requests over UDP.
add_qgc_test_suites(Pipeline/GstVideoReceiverPipelineTest LABELS Integration SHARDS 2 PROCESSORS 2)
add_qgc_test_suites(Pipeline/GstVideoReceiverRecordingTest LABELS Integration SHARDS 5)

# A GPU path's tests are built only where the GStreamer layer compiled the path
# (src/VideoManager/GStreamer/HwBuffers/CMakeLists.txt): a test that skips then tells of the host, not of the build.
function(_qgc_gst_test_has result definition)
    get_target_property(_definitions QGCGStreamer INTERFACE_COMPILE_DEFINITIONS)
    if("${definition}=1" IN_LIST _definitions)
        set(${result}
            TRUE
            PARENT_SCOPE
        )
    else()
        set(${result}
            FALSE
            PARENT_SCOPE
        )
    endif()
endfunction()
_qgc_gst_test_has(_qgc_test_any_gpu_path QGC_HAS_ANY_GPU_PATH)
_qgc_gst_test_has(_qgc_test_dmabuf QGC_HAS_GST_DMABUF_GPU_PATH)
_qgc_gst_test_has(_qgc_test_dmabuf_vulkan QGC_HAS_GST_DMABUF_VULKAN_IMPORT)
_qgc_gst_test_has(_qgc_test_glmemory QGC_HAS_GST_GLMEMORY_GPU_PATH)
_qgc_gst_test_has(_qgc_test_iosurface QGC_HAS_GST_IOSURFACE_GPU_PATH)
_qgc_gst_test_has(_qgc_test_d3d QGC_HAS_GST_D3D_GPU_PATH)

# moc reads these definitions in the test headers, and the classes built follow them, but AUTOMOC reruns moc in an
# existing build directory only when the files it read change. Removing its timestamp when the definitions change makes
# it run.
get_target_property(_qgc_gst_definitions QGCGStreamer INTERFACE_COMPILE_DEFINITIONS)
set(_qgc_gst_definitions_file "${CMAKE_CURRENT_BINARY_DIR}/gst-definitions.txt")
set(_qgc_gst_previous_definitions "")
if(EXISTS "${_qgc_gst_definitions_file}")
    file(READ "${_qgc_gst_definitions_file}" _qgc_gst_previous_definitions)
endif()
if(NOT _qgc_gst_previous_definitions STREQUAL "${_qgc_gst_definitions}")
    file(WRITE "${_qgc_gst_definitions_file}" "${_qgc_gst_definitions}")
    get_target_property(_qgc_unit_tests_dir QGCUnitTests BINARY_DIR)
    file(REMOVE "${_qgc_unit_tests_dir}/QGCUnitTests_autogen/timestamp")
endif()

if(_qgc_test_any_gpu_path)
    add_qgc_test_suites(HwBuffers/GstHwFrameTexturesTest LABELS Unit)
endif()

if(_qgc_test_dmabuf)
    add_qgc_test_suites(HwBuffers/dmabuf/GstHwBuffersDmaBufTest LABELS Unit)
    add_qgc_test(GstHwBuffersDmaBufPipelineTest LABELS Integration GPU)
endif()

if(_qgc_test_d3d)
    add_qgc_test_suites(HwBuffers/d3d/GstHwBuffersD3DTest LABELS Integration GPU)
endif()

# The path is iOS's too; the test decodes with VideoToolbox's desktop decoder.
if(MACOS AND _qgc_test_iosurface)
    add_qgc_test_suites(HwBuffers/apple/GstHwBuffersIOSurfaceTest LABELS Integration GPU)
endif()

if(LINUX AND (_qgc_test_dmabuf OR _qgc_test_glmemory))
    # Needs Qt on EGL, which the offscreen QPA lacks: xcb with xcb_egl, falling back to offscreen (and skipping)
    # without an X display.
    add_qgc_test_suites(HwBuffers/GstHwBuffersGlReadbackTest LABELS Integration GPU ENV_MODIFICATION "QT_QPA_PLATFORM=cmake_list_prepend:xcb" "QT_XCB_GL_INTEGRATION=set:xcb_egl")
endif()

if(LINUX AND _qgc_test_any_gpu_path)
    # Qt Quick on OpenGL, on the offscreen platform with GLX (Mesa llvmpipe), as VideoStreamOutputRenderTest has it,
    # and with the threaded render loop, whose order of initialisation the test needs.
    add_qgc_test_suites(
        HwBuffers/GstHwBuffersRhiCaptureTest LABELS Integration NoSanitizer ENV_MODIFICATION "QT_QUICK_BACKEND=set:rhi" "QSG_RHI_BACKEND=set:opengl" "QSG_RENDER_LOOP=set:threaded"
    )
endif()

if(_qgc_test_dmabuf_vulkan)
    # Needs a platform plugin with Vulkan support, which the offscreen QPA lacks too.
    add_qgc_test_suites(HwBuffers/GstHwBuffersVulkanReadbackTest LABELS Integration GPU ENV_MODIFICATION "QT_QPA_PLATFORM=cmake_list_prepend:xcb")
endif()

# The GstHarness tests need gst-check, which the GStreamer layer finds only for test builds and only where the SDK or
# distribution ships it (src/VideoManager/GStreamer/CMakeLists.txt).
if(TARGET GStreamer::Check)
    add_qgc_test_suites(
        Sink/gstqgc/GstQgcSinkHarnessTest
        Source/GstSourceFactoryHarnessTest
        LABELS Unit
    )
endif()
