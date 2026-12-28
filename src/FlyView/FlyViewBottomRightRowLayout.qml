import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.FlyView

RowLayout {
    TelemetryValuesBar {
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
