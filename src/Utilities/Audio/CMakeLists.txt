qt_add_library(
    QGCAudio STATIC
    AudioOutput.cc
    AudioOutput.h
)

target_link_libraries(
    QGCAudio
    PUBLIC
        Qt6::Core
        Qt6::TextToSpeech
    PRIVATE QGCLoggingCategory
)

target_include_directories(QGCAudio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# Public for its Qt module's plugins, see src/CMakeLists.txt
target_link_libraries(QGCCore PUBLIC QGCAudio)

# Uses a system-installed Piper if present. Piper is GPL and is run as a separate process, never bundled.
if(LINUX)
    qt_add_plugin(
        QGCPiperTts
        STATIC
        CLASS_NAME
        PiperTtsPlugin
        PiperTtsEngine.cc
        PiperTtsEngine.h
        PiperTtsPlugin.cc
        PiperTtsPlugin.h
    )

    target_link_libraries(
        QGCPiperTts
        PUBLIC
            Qt6::Core
            Qt6::TextToSpeech
        PRIVATE
            Qt6::Multimedia
            QGCLoggingCategory
    )

    target_include_directories(QGCPiperTts PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

    target_link_libraries(QGCAudio PRIVATE QGCPiperTts)
    target_compile_definitions(QGCAudio PRIVATE QGC_PIPER_TTS)
endif()

if(COMMAND qgc_configure_local_targets)
    qgc_configure_local_targets()
endif()
