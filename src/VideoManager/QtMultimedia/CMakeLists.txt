# ============================================================================
# Qt Multimedia Video Backend
# Network streams played by QMediaPlayer: the receiver without GStreamer, or by choice (VideoSettings::videoBackend)
# ============================================================================

qt_add_library(
    QGCQtMultimediaVideo STATIC
    QtMultimediaVideoReceiver.cc
    QtMultimediaVideoReceiver.h
    SharedVideoFrame.cc
    SharedVideoFrame.h
)

target_link_libraries(
    QGCQtMultimediaVideo
    PRIVATE
        QGCVideoReceiver
        QGCLoggingCategory
)
qgc_configure_local_targets()
