pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

QGCGroupBox {
    id: root

    property GPSReceiver receiver: QGroundControl.gpsManager.receiver
    property RTKSettings settings: QGroundControl.settingsManager.rtkSettings
    property SettingsFact autoConnectFact: settings.autoConnect as SettingsFact
    property alias serialPorts: connection.serialPorts
    property alias serialBaudRates: connection.serialBaudRates
    /// Hosts that already show receiver errors elsewhere can hide the inline message.
    property bool showErrorMessage: true
    property bool collapseSitePosition: false

    readonly property int role: settings.receiverRole.rawValue
    readonly property bool configuredBase: role === RTKSettings.ConfiguredBase
    readonly property int manufacturer: settings.baseReceiverManufacturers.rawValue
    readonly property int baseMode: settings.useFixedBasePosition.rawValue
    readonly property gpsReceiverPresentation presentation: receiver.capabilitiesFor(role, manufacturer)
    readonly property bool _ecef: settings.fixedBasePositionFormat.rawValue === RTKSettings.Ecef
    readonly property bool _editable: connection.editable
    readonly property list<string> _baseModeNames: settings.useFixedBasePosition.enumStrings
    // Automatic detection words the Quectel notes for a receiver that may not be one.
    readonly property string _quectelOnly: presentation.automatic
                                           ? qsTr("Applies only if a Quectel receiver is identified.") + " " : ""

    heading: qsTr("GNSS Receiver")

    component ModeButton: QGCRadioButton {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        focusPolicy: Qt.StrongFocus
        wrapMode: Text.Wrap
    }

    GPSFactComboField {
        fact: root.settings.receiverRole
        comboBox.objectName: "rtkReceiverRole"
        comboBox.enabled: root._editable
        note: root.configuredBase
              ? qsTr("QGroundControl configures a supported receiver as an RTK base station and forwards its RTCM corrections to vehicles.")
              : qsTr("QGroundControl never configures this receiver. Enable NMEA, u-blox UBX or Septentrio SBF position output using the manufacturer's tool. Auto baud listens without sending any commands. No survey-in status is inferred.")
    }

    GPSFactSwitchField {
        fact: root.settings.forwardReceiverRtcm
        note: root.settings.forwardReceiverRtcm.shortDescription
        shown: !root.configuredBase
        toggle.objectName: "rtkForwardReceiverRtcm"
        toggle.enabled: root._editable
    }

    GPSFactComboField {
        fact: root.settings.baseReceiverManufacturers
        shown: root.configuredBase
        comboBox.objectName: "rtkManufacturer"
        comboBox.enabled: root._editable

        GPSNoteLabel {
            objectName: "rtkAutomaticExplanation"
            visible: root.presentation.automatic
            text: root.settings.baseReceiverManufacturers.shortDescription
        }
    }

    GPSReceiverConnection {
        id: connection
        receiver: root.receiver
        namePrefix: "rtk"
        passive: root.presentation.passive
        anyDeviceLabel: root.configuredBase && root.autoConnectFact.rawValue ? qsTr("Any RTK receiver on USB") : ""
        connectionType: root.settings.connectionType
        tcpHost: root.settings.tcpHost
        tcpPort: root.settings.tcpPort
        udpPort: root.settings.udpPort
        serialDevice: root.settings.serialDevice
        serialBaudRate: root.settings.serialBaudRate
    }

    GPSNoteLabel {
        visible: root._editable && root.configuredBase
        text: root.presentation.automatic
              ? qsTr("If the identified receiver does not support the selected base mode, connecting fails and names the receiver. Auto baud tries every rate the supported receivers use.")
              : !root.presentation.specificReceiver
                ? qsTr("Select a receiver type and its connection to connect manually. Auto baud detects the rate of configurable receivers.")
                : qsTr("Connect only the selected receiver; automatic connections configure it too. A USB adapter's identity only decides which USB ports are tried, not the GNSS manufacturer.")
    }

    GPSNoteLabel {
        objectName: "rtkPersistentConfigurationWarning"
        visible: root.presentation.restartOnConnect
        text: root._quectelOnly + qsTr("Without permission to save, Quectel role and base settings must already match settings saved externally. The receiver restarts on connection. Survey-In counts accepted 1 Hz observations; its accuracy limit filters each observation and does not guarantee final position accuracy.")
    }

    GPSNoteLabel {
        objectName: "rtkSurveySavesPosition"
        visible: root.presentation.surveyMaySavePosition && root.baseMode === BaseModeDefinition.BaseSurveyIn
        text: root._quectelOnly + qsTr("The Quectel receiver may automatically store the completed survey position in its own memory.")
    }

    ColumnLayout {
        Layout.minimumWidth: 0
        visible: root.presentation.rtkBase
        enabled: root._editable

        ModeButton {
            objectName: "rtkSurveyMode"
            text: root._baseModeNames[BaseModeDefinition.BaseSurveyIn]
            checked: root.baseMode === BaseModeDefinition.BaseSurveyIn
            onClicked: root.settings.useFixedBasePosition.rawValue = BaseModeDefinition.BaseSurveyIn
            visible: root.presentation.surveyIn
        }
        ModeButton {
            objectName: "rtkFixedMode"
            text: root._baseModeNames[BaseModeDefinition.BaseFixed]
            checked: root.baseMode === BaseModeDefinition.BaseFixed
            onClicked: root.settings.useFixedBasePosition.rawValue = BaseModeDefinition.BaseFixed
        }
        ModeButton {
            text: root._baseModeNames[BaseModeDefinition.BaseReceiverAveraging]
            checked: root.baseMode === BaseModeDefinition.BaseReceiverAveraging
            onClicked: root.settings.useFixedBasePosition.rawValue = BaseModeDefinition.BaseReceiverAveraging
            visible: root.presentation.receiverAveraging
        }
    }

    GPSNoteLabel {
        visible: !root.receiver.baseModeSupported
        text: qsTr("The selected base mode is not supported by this receiver. Choose a supported mode explicitly.")
    }

    GPSFactTextField {
        fact: root.settings.receiverAveragingDuration
        shown: root.presentation.receiverAveraging && root.baseMode === BaseModeDefinition.BaseReceiverAveraging
        enabled: root._editable
        note: root.settings.receiverAveragingDuration.shortDescription
    }

    ColumnLayout {
        Layout.minimumWidth: 0
        spacing: ScreenTools.defaultFontPixelHeight / 2
        visible: root.baseMode === BaseModeDefinition.BaseSurveyIn
                 && (root.presentation.surveyAccuracy || root.presentation.surveyDuration)
        enabled: root._editable

        FactSlider {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            label: root.presentation.observationAccuracyFilter ? qsTr("Observation accuracy limit")
                                                               : root.settings.surveyInAccuracyLimit.label
            fact: root.settings.surveyInAccuracyLimit
            majorTickStepSize: 0.1
            visible: root.presentation.surveyAccuracy && (root.settings.surveyInAccuracyLimit as SettingsFact).userVisible
        }

        FactSlider {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            label: root.presentation.acceptedObservationTime ? qsTr("Accepted observation time")
                                                             : root.settings.surveyInMinObservationDuration.label
            fact: root.settings.surveyInMinObservationDuration
            majorTickStepSize: 10
            visible: root.presentation.surveyDuration
                     && (root.settings.surveyInMinObservationDuration as SettingsFact).userVisible
        }
    }

    // The fixed base position reads as one value, so its coordinates are not divided.
    ColumnLayout {
        Layout.minimumWidth: 0
        spacing: ScreenTools.defaultFontPixelHeight / 2
        visible: root.baseMode === BaseModeDefinition.BaseFixed && root.presentation.rtkBase
        enabled: root._editable

        GPSFactComboField {
            fact: root.settings.fixedBasePositionFormat
            comboBox.objectName: "rtkFixedBaseFormat"
        }
        GPSFactTextField {
            objectName: "rtkFixedBaseLatitude"
            fact: root.settings.fixedBasePositionLatitude
            shown: !root._ecef
        }
        GPSFactTextField {
            fact: root.settings.fixedBasePositionLongitude
            shown: !root._ecef
        }
        GPSFactTextField {
            fact: root.settings.fixedBasePositionAltitude
            shown: !root._ecef
        }
        GPSBaseEcef {
            id: ecef
            settings: root.settings
            visible: root._ecef
        }
        GPSFactTextField {
            objectName: "rtkAntennaHeight"
            fact: root.settings.fixedBaseAntennaHeight
            enabled: !ecef.pending
            note: fact.shortDescription
        }
        GPSBasePositionPreview {
            objectName: "rtkAntennaAltitude"
            site: root.settings.fixedBasePosition
            showCoordinates: false
            visible: !ecef.pending && (site.antennaHeight > 0 || warning)
        }
        GPSFactTextField {
            fact: root.settings.fixedBasePositionAccuracy
            shown: root.presentation.fixedBaseAccuracy
            enabled: !ecef.pending
        }
    }

    GPSBaseSites {
        settings: root.settings
        editable: root._editable
        enabled: !ecef.pending
        collapsePosition: root.collapseSitePosition
        visible: root.baseMode === BaseModeDefinition.BaseFixed && root.presentation.rtkBase
    }

    GPSFactField {
        id: corrections
        objectName: "rtkCorrectionConstellations"
        fact: root.settings.baseCorrectionConstellations
        shown: root.configuredBase && root.presentation.correctionConstellations !== 0
        enabled: root._editable
        note: fact.shortDescription + (root.presentation.automatic
              ? " " + qsTr("Receivers without individual output controls send their standard set.") : "")

        Flow {
            objectName: "rtkConstellationOptions"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: ScreenTools.defaultFontPixelWidth

            QGCCheckBox {
                text: qsTr("GPS")
                checked: true
                enabled: false
            }
            Repeater {
                model: corrections.fact.bitmaskStrings
                delegate: QGCCheckBox {
                    required property int index
                    required property string modelData
                    readonly property int mask: corrections.fact.bitmaskValues[index]
                    text: modelData
                    visible: (root.presentation.correctionConstellations & mask) !== 0
                    checked: (corrections.fact.rawValue & mask) !== 0
                    focusPolicy: Qt.StrongFocus
                    onClicked: corrections.fact.rawValue = checked ? corrections.fact.rawValue | mask
                                                                    : corrections.fact.rawValue & ~mask
                }
            }
        }
    }

    GPSFactSwitchField {
        fact: root.settings.compactRtcmCorrections
        note: root.settings.compactRtcmCorrections.shortDescription
        shown: root.configuredBase && root.presentation.compactObservations
        toggle.objectName: "rtkCompactRtcm"
        toggle.enabled: root._editable
    }

    ColumnLayout {
        Layout.minimumWidth: 0
        spacing: ScreenTools.defaultFontPixelHeight / 4
        visible: root.presentation.persistentConfiguration

        QGCCheckBox {
            objectName: "rtkPersistentChangesCheckBox"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: root.presentation.automatic ? qsTr("Allow flash save and restart if a Quectel receiver is identified")
                                              : qsTr("Allow flash save and restart")
            focusPolicy: Qt.StrongFocus
            wrapMode: Text.Wrap
            enabled: root._editable
            checked: root.receiver.persistentChangesAllowed
            onClicked: root.receiver.persistentChangesAllowed = checked
        }

        GPSNoteLabel {
            objectName: "rtkPersistentConsentWarning"
            text: root._quectelOnly + qsTr("For this connection only, allow QGroundControl to write requested base role or base-setting changes to receiver flash and restart it. Changes may remain saved even if reconnecting fails. No factory reset is performed. Permission is cleared after each attempt and is never used by automatic connections. To use the receiver as a rover again, restore its role with Quectel QGNSS or $PQTMCFGRCVRMODE,W,1 followed by $PQTMSAVEPAR.")
        }
    }

    GPSFactSwitchField {
        fact: root.autoConnectFact
        note: root.autoConnectFact.rawValue ? root.autoConnectFact.shortDescription : ""
        toggle.objectName: "rtkAutoConnect"
    }

    GPSNoteLabel {
        objectName: "rtkErrorMessage"
        visible: root.showErrorMessage && text.length > 0
        text: root.receiver.errorMessage || ""
    }

    ColumnLayout {
        Layout.minimumWidth: 0
        visible: root.receiver.surveyDecisionRequired
        spacing: ScreenTools.defaultFontPixelHeight / 4

        GPSNoteLabel {
            text: root.baseMode === BaseModeDefinition.BaseSurveyIn
                  ? qsTr("Automatic connection is paused. Use the existing survey only if the antenna has stayed in place. The duration and accuracy settings must match.")
                  : qsTr("Automatic connection is paused. Switching to a fixed position will discard the existing survey.")
        }

        GPSNoteLabel {
            objectName: "rtkSurveyIdentityWarning"
            visible: root.receiver.surveyIdentityUnverified
            text: qsTr("This USB receiver has no unique serial number. Check which receiver is connected before using or discarding its survey.")
        }

        QGCButton {
            objectName: "rtkLeaveSurvey"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: qsTr("Leave receiver unchanged")
            onClicked: {
                if (root.receiver.surveyDecisionRequired) {
                    root.receiver.disconnectReceiver()
                }
            }
        }

        QGCButton {
            objectName: "rtkContinueSurvey"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: qsTr("Use existing survey")
            visible: root.baseMode === BaseModeDefinition.BaseSurveyIn
            enabled: root.receiver.canConnect && !discardSurvey.checked
            onClicked: root.receiver.continueSurvey()
        }

        QGCCheckBox {
            id: discardSurvey
            objectName: "rtkDiscardSurvey"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: qsTr("Discard the receiver's survey and all its observations")
            onVisibleChanged: checked = false
        }

        QGCButton {
            objectName: "rtkReplaceSurvey"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: root.baseMode === BaseModeDefinition.BaseSurveyIn ? qsTr("Start new survey") : qsTr("Use fixed position")
            enabled: discardSurvey.checked && !ecef.pending && root.receiver.canConnect
            onClicked: {
                if (enabled) {
                    discardSurvey.checked = false
                    root.receiver.replaceSurvey()
                }
            }
        }
    }

    GPSReceiverConnectButton {
        objectName: "rtkConnectButton"
        visible: !root.receiver.surveyDecisionRequired
        pendingEdits: ecef.pending
        receiver: root.receiver
    }

    // The permission is for the configuration shown here, so leaving the page withdraws it.
    Component.onDestruction: {
        if (receiver) {
            receiver.persistentChangesAllowed = false
        }
    }
}
