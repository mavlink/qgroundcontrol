# ============================================================================
# Qt Multimedia Video Backend
# Network streams played by QMediaPlayer: the receiver without GStreamer, or by choice (VideoSettings::videoBackend)
# ============================================================================

target_sources(
    QGCCore
    PRIVATE
        QtMultimediaVideoReceiver.cc
        QtMultimediaVideoReceiver.h
        SharedVideoFrame.cc
        SharedVideoFrame.h
)

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
