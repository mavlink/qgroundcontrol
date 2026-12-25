import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.FactControls
import QGroundControl.Controls

FirstRunPrompt {
    title: qsTr("Preferences")
    promptId: QGroundControl.corePlugin.initialSetupPromptId

    property var _appSettings: QGroundControl.settingsManager.appSettings
    property var _unitsSettings: QGroundControl.settingsManager.unitsSettings
    property bool _multipleFirmware: !QGroundControl.singleFirmwareSupport
    property bool _multipleVehicleTypes: !QGroundControl.singleVehicleSupport

    onAccepted: {
        if (_appSettings.preferredFirmwareClass.rawValue !== 0) {
            _appSettings.offlineEditingFirmwareClass.rawValue = _appSettings.preferredFirmwareClass.rawValue
        }
        if (_appSettings.preferredVehicleClass.rawValue !== 0) {
            _appSettings.offlineEditingVehicleClass.rawValue = _appSettings.preferredVehicleClass.rawValue
        }
    }

    ColumnLayout {
        spacing: ScreenTools.defaultFontPixelHeight

        QGCGroupBox {
            Layout.fillWidth: true
            visible: QGroundControl.corePlugin.showInitialSetupVehiclePreferences
            heading: qsTr("Vehicle Preferences")
            headingDescription: qsTr("Select the firmware and vehicle type you typically use.")

            LabelledFactComboBox {
                Layout.fillWidth: true
                label: qsTr("Preferred Firmware")
                fact: _appSettings.preferredFirmwareClass
                indexModel: false
                visible: _multipleFirmware
            }

            LabelledFactComboBox {
                Layout.fillWidth: true
                label: qsTr("Preferred Vehicle")
                fact: _appSettings.preferredVehicleClass
                indexModel: false
                visible: _multipleVehicleTypes
            }
        }

        QGCGroupBox {
            Layout.fillWidth: true
            visible: QGroundControl.corePlugin.showInitialSetupMeasurementUnits
            heading: qsTr("Measurement Units")
            headingDescription: qsTr("Choose the measurement units you want to use. You can also change it later in General Settings.")

            RowLayout {
                Layout.fillWidth: true
                spacing: ScreenTools.defaultFontPixelWidth * 2

                QGCLabel {
                    Layout.fillWidth: true
                    text: qsTr("System of units")
                }

                QGCComboBox {
                    sizeToContents: true
                    model: [ qsTr("Metric System"), qsTr("Imperial System") ]
                    currentIndex: _unitsSettings.horizontalDistanceUnits.value === UnitsSettings.HorizontalDistanceUnitsMeters ? 0 : 1
                    onActivated: (index) => { _unitsSettings.setSystemOfUnits(index === 0) }
                }
            }
        }
    }
}
