pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// Saved NTRIP connections in failover order.
QGCGroupBox {
    id: root

    property NTRIPManager ntripManager: QGroundControl.gpsManager.ntrip
    property bool _useFailed: false
    readonly property bool _failover: root._ntrip.ntripFailoverEnabled.rawValue
    readonly property list<string> _issues: root.ntripManager.failoverIssues
    readonly property string _selectedIssue: root._issues[casterPicker.currentIndex] ?? ""
    readonly property NTRIPSettings _ntrip: QGroundControl.settingsManager.ntripSettings
    /// The server and mountpoint settings are locked while the connection is on, and a saved caster would write them.
    readonly property bool _isActive: root._ntrip.ntripServerConnectEnabled.rawValue

    function _save(name: string) {
        casterSave.failed = !root._ntrip.saveConnectionAsCaster(name)
        if (!casterSave.failed) {
            casterPicker.currentIndex = casterPicker.find(name)
        }
    }

    function _move(offset: int) {
        const target = casterPicker.currentIndex + offset
        if (root._ntrip.moveSavedCaster(casterPicker.currentText, target)) {
            casterPicker.currentIndex = target
        }
    }

    Layout.fillWidth: true
    heading: qsTr("Saved Casters")
    visible: root._ntrip.userVisible

    on_IsActiveChanged: _useFailed = false

    GPSField {
        objectName: "ntripSavedCasterList"
        label: qsTr("Saved casters")
        note: root._isActive
              ? qsTr("Disconnect to use a saved caster.")
              : qsTr("Use Caster replaces the server and mountpoint settings above with the selected caster.")
        visible: root._ntrip.savedCasters.length > 0

        QGCComboBox {
            id: casterPicker
            objectName: "ntripSavedCasterPicker"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            model: root._ntrip.savedCasters
            textRole: "name"
            onCurrentTextChanged: root._useFailed = false
        }

        GPSNoteLabel {
            objectName: "ntripSavedCasterPreview"
            visible: text !== ""
            text: {
                const caster = root._ntrip.savedCasters[casterPicker.currentIndex]
                if (!caster) {
                    return ""
                }
                const mountpoint = caster.mountpoint || qsTr("No mountpoint")
                return [caster.endpoint, mountpoint, caster.useTls ? qsTr("TLS") : qsTr("No TLS")].join(" · ")
            }
        }

        GPSNoteLabel {
            objectName: "ntripActiveBackup"
            visible: root.ntripManager.activeBackup !== ""
            text: qsTr("Using backup “%1”").arg(root.ntripManager.activeBackup)
        }

        GPSButton {
            objectName: "ntripReturnToPrimary"
            visible: root.ntripManager.activeBackup !== ""
            text: qsTr("Return to Primary Caster")
            onClicked: root.ntripManager.returnToPrimary()
        }

        GPSNoteLabel {
            objectName: "ntripSavedCasterUseFailed"
            visible: root._useFailed
            warning: true
            text: qsTr("Could not use this caster. Check the trusted certificate and save the profile again.")
        }

        GPSNoteLabel {
            objectName: "ntripSavedCasterIssue"
            warning: true
            visible: root._failover && root._selectedIssue !== ""
            text: qsTr("Skipped during failover. %1").arg(root._selectedIssue)
        }

        RowLayout {
            spacing: ScreenTools.defaultFontPixelWidth

            GPSButton {
                objectName: "ntripSavedCasterUse"
                text: qsTr("Use Caster")
                enabled: !root._isActive && casterPicker.currentIndex >= 0
                onClicked: root._useFailed = !root._ntrip.useSavedCaster(casterPicker.currentText)
            }

            GPSButton {
                objectName: "ntripSavedCasterDelete"
                text: qsTr("Delete Caster")
                enabled: casterPicker.currentIndex >= 0
                onClicked: {
                    const name = casterPicker.currentText
                    QGroundControl.showMessageDialog(root, text, qsTr("Delete “%1” and its saved credentials?").arg(name),
                        Dialog.Ok | Dialog.Cancel, () => root._ntrip.removeSavedCaster(name))
                }
            }
        }

        RowLayout {
            spacing: ScreenTools.defaultFontPixelWidth
            visible: casterPicker.count > 1

            GPSButton {
                objectName: "ntripSavedCasterUp"
                text: qsTr("Move Up")
                enabled: casterPicker.currentIndex > 0
                onClicked: root._move(-1)
            }

            GPSButton {
                objectName: "ntripSavedCasterDown"
                text: qsTr("Move Down")
                enabled: casterPicker.currentIndex >= 0 && casterPicker.currentIndex < casterPicker.count - 1
                onClicked: root._move(1)
            }
        }
    }

    GPSField {
        label: qsTr("Save current server and mountpoint")
        note: qsTr("Caster profiles include the username and password in local settings.")

        QGCTextField {
            id: casterName
            objectName: "ntripSavedCasterName"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            maximumLength: NTRIPSettings.MaxSavedCasterNameLength
            placeholderText: qsTr("Caster name")
            onTextChanged: casterSave.failed = false
        }

        GPSButton {
            id: casterSave
            objectName: "ntripSavedCasterSave"

            property bool failed: false

            text: qsTr("Save Caster")
            enabled: casterName.text.trim() !== "" && root._ntrip.ntripServerHostAddress.rawValue !== ""
            onClicked: {
                const name = casterName.text.trim()
                if (casterPicker.find(name) >= 0) {
                    QGroundControl.showMessageDialog(root, qsTr("Replace Caster"),
                        qsTr("Replace “%1” and its saved credentials with the current settings?").arg(name),
                        Dialog.Ok | Dialog.Cancel, () => root._save(name))
                } else {
                    root._save(name)
                }
            }
        }

        GPSNoteLabel {
            objectName: "ntripSavedCasterSaveFailed"
            visible: casterSave.failed
            warning: true
            text: qsTr("Could not save the caster. Check the name and server settings or delete a caster if the list is full.")
        }
    }

    GPSFactSwitchField {
        fact: root._ntrip.ntripFailoverEnabled
        note: root._ntrip.ntripFailoverEnabled.shortDescription
        toggle.objectName: "ntripFailoverSwitch"
    }

    GPSNoteLabel {
        objectName: "ntripNoBackup"
        warning: true
        visible: root._failover && !root._issues.includes("")
        text: qsTr("No saved caster is available for failover.")
    }

    Connections {
        target: root._ntrip
        function onSavedCastersChanged() {
            root._useFailed = false
            casterSave.failed = false
        }
    }
}
