# ============================================================================
# Camera Module
# MAVLink camera control and video stream management
# ============================================================================

target_sources(
    QGCCore
    PRIVATE
        CameraMetaData.cc
        CameraMetaData.h
        MavlinkCameraControlInterface.cc
        MavlinkCameraControlInterface.h
        QGCCameraIO.cc
        QGCCameraIO.h
        QGCCameraManager.cc
        QGCCameraManager.h
        QGCVideoStreamInfo.cc
        QGCVideoStreamInfo.h
        SimulatedCameraControl.cc
        SimulatedCameraControl.h
        VehicleCameraControl.cc
        VehicleCameraControl.h
)

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ----------------------------------------------------------------------------
# Camera Metadata Resources
# ----------------------------------------------------------------------------
qt_add_resources(
    QGCCore json_mavlink_camera
    PREFIX "/json"
    FILES
        CameraMetaData.json
)

qt_add_resources(
    QGCCore camera_qmlimages
    PREFIX "/qmlimages"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/images"
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/images/camera_photo.svg"
        "${CMAKE_CURRENT_SOURCE_DIR}/images/camera_video.svg"
)
