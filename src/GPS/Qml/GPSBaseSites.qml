pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

// Saving or deleting a site leaves the connection as it is, so only using one waits for a disconnect.
ColumnLayout {
    id: root

    required property RTKSettings settings
    required property bool editable

    property bool _confirming: false
    property string _error: ""

    Layout.minimumWidth: 0
    spacing: ScreenTools.defaultFontPixelHeight / 2

    GPSField {
        label: qsTr("Saved base sites")
        note: qsTr("Use Site replaces the base position above with the selected site.")
        visible: root.settings.baseSiteNames.length > 0

        QGCComboBox {
            id: baseSitePicker
            objectName: "rtkBaseSitePicker"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            model: root.settings.baseSiteNames
            onCurrentTextChanged: root._confirming = false
        }

        RowLayout {
            spacing: ScreenTools.defaultFontPixelWidth

            QGCButton {
                objectName: "rtkBaseSiteUse"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.Wrap
                focusPolicy: Qt.StrongFocus
                text: qsTr("Use Site")
                enabled: root.editable
                onClicked: {
                    if (enabled) {
                        root._error = root.settings.useBaseSite(baseSitePicker.currentText) ? "" : qsTr("Could not apply the selected site.")
                    }
                }
            }

            QGCButton {
                objectName: "rtkBaseSiteDelete"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                wrapMode: Text.Wrap
                focusPolicy: Qt.StrongFocus

                text: root._confirming ? qsTr("Confirm Delete") : qsTr("Delete Site")
                onActiveFocusChanged: {
                    if (!activeFocus) {
                        root._confirming = false
                    }
                }
                onClicked: {
                    if (root._confirming) {
                        root._confirming = false
                        root._error = root.settings.removeBaseSite(baseSitePicker.currentText) ? "" : qsTr("Could not delete the selected site.")
                    } else {
                        root._confirming = true
                    }
                }
            }
        }
    }

    GPSField {
        label: qsTr("Save base position as site")

        QGCTextField {
            id: baseSiteName
            objectName: "rtkBaseSiteName"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            maximumLength: RTKSettings.MaxBaseSiteNameLength
            placeholderText: qsTr("Site name")
            onTextChanged: root._error = ""
        }

        QGCButton {
            id: baseSiteSave
            objectName: "rtkBaseSiteSave"

            readonly property bool replacing: root.settings.baseSiteNames.includes(baseSiteName.text.trim())
            readonly property bool full: !replacing && root.settings.baseSiteNames.length >= RTKSettings.MaxBaseSites

            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            focusPolicy: Qt.StrongFocus
            text: replacing ? qsTr("Replace Site") : qsTr("Save Site")
            enabled: baseSiteName.text.trim() !== "" && !full
            onClicked: {
                if (root.settings.saveFixedBasePositionAsSite(baseSiteName.text)) {
                    root._error = ""
                    baseSitePicker.currentIndex = baseSitePicker.find(baseSiteName.text.trim())
                    baseSiteName.clear()
                } else {
                    root._error = qsTr("Could not save the site. Check the fixed position and accuracy.")
                }
            }
        }

        GPSNoteLabel {
            objectName: "rtkBaseSiteSaveFailed"
            visible: root._error.length > 0 || (baseSiteSave.full && baseSiteName.text.trim().length > 0)
            warning: true
            text: root._error || qsTr("The site list is full. Delete a site or replace an existing one.")
        }
    }

    Connections {
        target: root.settings
        function onBaseSitesChanged() {
            root._error = ""
            root._confirming = false
        }
    }
}
