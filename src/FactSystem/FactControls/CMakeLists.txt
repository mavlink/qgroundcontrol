qt_add_library(FactControlsModule STATIC)

qgc_add_qml_module(
    FactControlsModule
    URI QGroundControl.FactControls
    VERSION 1.0
    RESOURCE_PREFIX /qml
    QML_FILES
        AltitudeFactTextField.qml
        FactBitMaskCheckBoxSlider.qml
        FactBitmask.qml
        FactCheckBox.qml
        FactCheckBoxSlider.qml
        FactComboBox.qml
        FactLabel.qml
        FactTextField.qml
        FactTextFieldGrid.qml
        FactTextFieldSlider.qml
        LabelledFactBrowse.qml
        LabelledFactComboBox.qml
        LabelledFactLabel.qml
        LabelledFactIncrementer.qml
        LabelledFactTextField.qml
    NO_PLUGIN
)

qgc_configure_local_targets()
