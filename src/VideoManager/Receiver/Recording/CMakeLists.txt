# ============================================================================
# Recordings
# What the receivers' recordings share: their parts, when each starts and ends, and QtVideoRecorder, the QMediaRecorder
# that the Qt Multimedia receiver and the USB camera record with
# ============================================================================

target_sources(
    QGCVideoReceiver
    PRIVATE
        QtVideoRecorder.cc
        QtVideoRecorder.h
        RecordingController.cc
        RecordingController.h
        RecordingPlan.cc
        RecordingPlan.h
)
target_include_directories(QGCVideoReceiver PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
