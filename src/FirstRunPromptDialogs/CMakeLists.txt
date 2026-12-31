qt_add_library(FirstRunPromptDialogsModule STATIC)

qgc_add_qml_module(
    FirstRunPromptDialogsModule
    URI QGroundControl.FirstRunPromptDialogs
    VERSION 1.0
    RESOURCE_PREFIX /qml
    QML_FILES
        FirstRunPrompt.qml
        InitialSetupPrompt.qml
    NO_PLUGIN
)

qgc_configure_local_targets()
