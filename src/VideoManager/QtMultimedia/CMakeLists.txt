# ============================================================================
# Qt Multimedia Video Backend
# Network streams played by QMediaPlayer: the receiver without GStreamer, or by choice (VideoSettings::videoBackend)
# ============================================================================

qgc_add_module(
    SOURCES
        QtMultimediaVideoReceiver.cc
        QtMultimediaVideoReceiver.h
        SharedVideoFrame.cc
        SharedVideoFrame.h
)
