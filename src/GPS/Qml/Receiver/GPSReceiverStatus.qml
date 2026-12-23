pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// Live GNSS receiver status, shared by the GPS indicator and the receiver settings page.
QGCGroupBox {
    id: root

    property GPSReceiver receiver: QGroundControl.gpsManager.receiver
    /// The receiver's status Facts.
    readonly property GPSReceiverFactGroup facts: root.receiver.facts
    /// Keep the group visible without a receiver, showing disconnectedText.
    property bool showWhenDisconnected: false
    property bool collapseSurveyPosition: false
    property string disconnectedText: qsTr("No GNSS receiver connected.")

    readonly property bool _connected: root.facts.telemetryAvailable
    readonly property bool _surveyConnected: root.receiver.activeBaseMode === BaseModeDefinition.BaseSurveyIn
    // GPSManager can only save the position reported by its own receiver.
    readonly property bool _ownSurvey: root._connected && root._surveyConnected && root.receiver === QGroundControl.gpsManager.receiver
    readonly property bool _showSurveyPrompt: root._ownSurvey && root.facts.canSaveCurrentBasePosition
    readonly property bool _surveySaved: root.facts.currentBasePositionSaved

    function _showSignals() {
        if (mainWindow.allowViewSwitch()) {
            mainWindow.closeIndicatorDrawer()
            mainWindow.showAnalyzeTool("qrc:/qml/QGroundControl/GPS/Analyze/GNSSPage.qml", { initialReceiver: root.receiver, showSatellites: true })
        }
    }

    heading: qsTr("GNSS Receiver Status")
    visible: root._connected || root.receiver.canDisconnect || root.receiver.surveyDecisionRequired
             || root.receiver.errorMessage.length > 0 || root.showWhenDisconnected

    QGCPalette { id: statusPalette }

    /// A status Fact, labelled with its description.
    component FactRow: LabelledLabel {
        required property Fact fact
        label: fact.shortDescription
        labelText: fact.enumOrValueString
    }

    GPSNoteLabel {
        objectName: "rtkReceiverStatus"
        warning: root.receiver.surveyOverdue || root.receiver.fixedBaseMismatch
        text: root.receiver.statusText || root.disconnectedText
    }

    GPSNoteLabel {
        objectName: "gpsReceiverError"
        visible: text.length > 0
        warning: true
        text: root.receiver.errorMessage
    }

    QGCButton {
        objectName: "gpsSetUpPosition"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        visible: root.receiver.canSetUpPosition
        text: qsTr("Set up as position receiver")
        onClicked: QGroundControl.showMessageDialog(root, text,
                                                    qsTr("This works with u-blox receivers. QGroundControl turns on position output and lets the receiver use corrections. "
                                                         + "A receiver that is set up as a base stops being one, and its survey is lost. "
                                                         + "The receiver's saved settings stay the same and return when you turn it off and on."),
                                                    Dialog.Ok | Dialog.Cancel, () => root.receiver.setUpPosition())
    }

    QGCButton {
        objectName: "gpsReturnToPassive"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        visible: root.receiver === QGroundControl.gpsManager.receiver && QGroundControl.gpsManager.baseStartFailed
        text: qsTr("Return to Passive")
        onClicked: QGroundControl.gpsManager.returnToPassive()
    }

    GPSNoteLabel {
        objectName: "gpsUnstableConnection"
        visible: root.receiver.diagnostics.unstable
        warning: true
        text: qsTr("Unstable connection. At least three failures in the last minute. Check connection details.")
    }

    GPSNoteLabel {
        objectName: "gpsWaitingForData"
        visible: root._connected && root.receiver.diagnostics.uptimeSeconds >= 0 && root.receiver.diagnostics.messageAgeSeconds < 0
        text: qsTr("Waiting for receiver data...")
    }

    QGCButton {
        objectName: "gpsRetryNow"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
        visible: root.receiver.diagnostics.retrySeconds > 0
        text: qsTr("Retry now")
        onClicked: root.receiver.retryNow()
    }

    GPSNoteLabel {
        objectName: "rtkCorrectionOutputWarning"
        visible: text.length > 0
        warning: true
        text: root.receiver.correctionOutputWarning
    }

    GPSNoteLabel {
        objectName: "gpsCorrectionUseWarning"
        visible: text.length > 0
        warning: true
        text: root.receiver.correctionUseWarning
    }

    LabelledLabel {
        objectName: "rtkDetectedReceiver"
        visible: root.receiver.hasReceiver && root.receiver.detectedReceiver.length > 0
        label: qsTr("Detected")
        labelText: root.receiver.detectedReceiver
        labelTextFormat: Text.PlainText
    }

    GPSWrappingRow {
        objectName: "rtkReceiverIdentity"
        visible: root._connected && root.receiver.receiverIdentity.length > 0
        label: qsTr("Receiver")
        labelText: root.receiver.receiverIdentity
        labelWrapMode: Text.WrapAnywhere
    }

    GPSWrappingRow {
        objectName: "rtkReceiverEndpoint"
        visible: root.receiver.hasReceiver && root.receiver.activeEndpoint.length > 0
        label: qsTr("Connection")
        labelText: root.receiver.activeEndpoint
        labelWrapMode: Text.WrapAnywhere
    }

    // Values the receiver does not report are not shown. Each row appears with its value, at the Facts' update rate.
    GPSWrappingRow {
        objectName: "rtkFixType"
        label: root.facts.fixType.shortDescription
        labelText: root.facts.fixType.enumOrValueString
        visible: root._connected && root.facts.fixType.value !== GPSFixQuality.Unknown
    }

    GPSWrappingRow {
        objectName: "gpsCorrectionAge"
        label: qsTr("Correction age")
        labelText: root.receiver.correctionAge
        visible: root._connected && labelText !== ""
    }

    GPSReceiverSurveyProgress {
        receiver: root.receiver
        collapsePosition: root.collapseSurveyPosition
        visible: root._connected && root._surveyConnected
    }

    GPSNoteLabel {
        objectName: "rtkSurveySaveProblem"
        visible: root._ownSurvey && text !== ""
        warning: true
        text: root.facts.surveySaveProblem
    }

    GPSNoteLabel {
        objectName: "rtkSurveyCompletePrompt"
        visible: root._showSurveyPrompt
        warning: root.facts.basePositionSaveFailed
        text: {
            if (warning) {
                return qsTr("The survey position could not be saved. Try again.")
            }
            return root._surveySaved
                   ? qsTr("Survey position saved. Select Fixed position to start from it next time.")
                   : qsTr("Survey complete. Save this position to start the base from it next time.")
        }
    }

    QGCTextField {
        id: surveySiteName
        objectName: "rtkSurveySiteName"

        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: root._showSurveyPrompt && !root._surveySaved
        maximumLength: RTKSettings.MaxBaseSiteNameLength
        placeholderText: qsTr("Site name (optional)")
        onVisibleChanged: {
            if (!visible) {
                clear()
            }
        }
    }

    GPSNoteLabel {
        objectName: "rtkSurveySiteNotice"
        visible: surveySiteName.visible && (surveySave.replacing || surveySave.full)
        warning: true
        text: surveySave.full
              ? qsTr("The site list is full. Delete a site or leave the name blank to save only the fixed position.")
              : qsTr("Saving will replace the site with this name.")
    }

    GPSSiteSaveButton {
        id: surveySave
        objectName: "rtkSurveySaveButton"
        settings: QGroundControl.settingsManager.rtkSettings
        siteName: surveySiteName.text
        survey: true
        visible: surveySiteName.visible
        onSaveRequested: (name) => QGroundControl.gpsManager.saveCurrentBasePosition(name)
    }

    Connections {
        target: root.facts
        function onCurrentBasePositionChanged() { surveySave.invalidateConfirmation() }
    }

    Connections {
        target: root.facts.currentAccuracy
        function onRawValueChanged() { surveySave.invalidateConfirmation() }
    }

    GPSSiteAverager {
        objectName: "gpsSiteAverager"
        averaging: root.receiver.siteAveraging
        showCoordinates: !root.collapseSurveyPosition
        // The position receiver is never a base, and UDP cannot configure one.
        canStartBase: root.receiver === QGroundControl.gpsManager.receiver && root.receiver.effectiveConnectionType !== RTKSettings.Udp
        visible: root._connected && needed
        onStartBaseRequested: (site) => QGroundControl.gpsManager.startBaseAtSite(site)
    }

    GPSWrappingRow {
        objectName: "rtkSatellites"
        label: qsTr("Satellites")
        labelText: root.receiver.satellitesText
        visible: root._connected && labelText !== ""
    }

    FactRow {
        objectName: "rtkJamming"
        fact: root.facts.jammingState
        visible: root._connected && root.facts.jammingState.rawValue > 0
    }

    FactRow {
        objectName: "rtkSpoofing"
        fact: root.facts.spoofingState
        visible: root._connected && root.facts.spoofingState.rawValue > 0
    }

    FactRow {
        objectName: "rtkAntenna"
        fact: root.facts.antennaState
        visible: root._connected && root.facts.antennaState.rawValue > 0
    }

    GPSConnectionDetails {
        receiver: root.receiver
    }

    ColumnLayout {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        spacing: ScreenTools.defaultFontPixelHeight / 3
        visible: root._connected && root.facts.constellations.length > 0

        RowLayout {
            Layout.fillWidth: true

            GPSNoteLabel {
                text: qsTr("Used / In view")
                color: statusPalette.textSecondary
            }

            QGCButton {
                objectName: "gpsShowSignals"
                visible: root.facts.satellites.length > 0
                text: qsTr("Signals")
                onClicked: root._showSignals()
            }
        }

        GPSConstellationCounts {
            facts: root.facts
        }
    }
}
