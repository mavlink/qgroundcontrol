import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.FlyView

RowLayout {
    readonly property real valuesHeight: valuesBar.height
    /// Width right of the values, which the instrument panel takes
    readonly property real valuesRightInset: instrumentPanel.visible ? width - instrumentPanel.x : 0

    TelemetryValuesBar {
        id:                     valuesBar
        objectName:             "flyViewValuesBar"
        Layout.alignment:       Qt.AlignBottom
        extraWidth:             instrumentPanel.extraValuesWidth
        settingsGroup:          factValueGrid.telemetryBarSettingsGroup
        specificVehicleForCard: null // Tracks active vehicle
    }

    FlyViewInstrumentPanel {
        id:                 instrumentPanel
        objectName:         "flyViewInstrumentPanel"
        Layout.alignment:   Qt.AlignBottom
        visible:            QGroundControl.corePlugin.options.flyView.showInstrumentPanel && _showSingleVehicleUI
    }
}
