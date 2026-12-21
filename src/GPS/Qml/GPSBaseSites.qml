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
    property bool collapsePosition: false

    readonly property rtkBaseSite _selected: baseSitePicker.currentIndex >= 0 && baseSitePicker.currentIndex < settings.baseSites.length
                                            ? settings.baseSites[baseSitePicker.currentIndex] : settings.fixedBasePosition
    readonly property bool _matches: _selected.matchesPosition(settings.fixedBasePosition)
    property bool _confirming: false
    property string _error: ""

    Layout.minimumWidth: 0
    spacing: ScreenTools.defaultFontPixelHeight / 2
    onEditableChanged: baseSiteSave.cancelConfirmation()

    GPSField {
        label: qsTr("Saved base sites")
        visible: root.settings.baseSiteNames.length > 0

        QGCComboBox {
            id: baseSitePicker
            objectName: "rtkBaseSitePicker"

            readonly property list<string> siteNames: root.settings.baseSiteNames

            // A live binding would change the preview while the operator edits the fixed position.
            function _selectConfiguredSite() {
                if (count > 0) {
                    const position = root.settings.fixedBasePosition
                    currentIndex = Math.max(0, root.settings.baseSites.findIndex(site => site.matchesPosition(position)))
                }
            }

            Layout.fillWidth: true
            Layout.minimumWidth: 0
            onVisibleChanged: {
                if (visible) {
                    _selectConfiguredSite()
                }
            }
            // Replacing a combo box model selects the first row. Keep this panel's selection by name.
            onSiteNamesChanged: {
                const restoredIndex = siteNames.indexOf(currentText)
                model = siteNames
                if (restoredIndex >= 0) {
                    currentIndex = restoredIndex
                }
            }
            onCurrentTextChanged: {
                root._confirming = false
                baseSiteSave.cancelConfirmation()
            }

            Component.onCompleted: _selectConfiguredSite()
        }

        GPSNoteLabel {
            objectName: "rtkBaseSiteMatch"
            text: root._matches ? qsTr("This site matches the configured fixed position.")
                                : qsTr("This site differs from the configured fixed position. Use Site applies it for the next connection.")
        }

        QGCCheckBox {
            id: showPosition
            objectName: "rtkShowSitePosition"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            wrapMode: Text.Wrap
            text: qsTr("Show saved position")
            visible: root.collapsePosition
            onVisibleChanged: if (!visible) checked = false
        }

        GPSNoteLabel {
            objectName: "rtkBaseSitePreview"
            visible: !root.collapsePosition || showPosition.checked
            text: {
                if (!visible) {
                    return ""
                }
                const site = root._selected
                const units = QGroundControl.unitsConversion
                return qsTr("Latitude %1\nLongitude %2\nEllipsoid height (WGS84) %3 %4\nAntenna height %5 %6\nAccuracy %7 %8")
                       .arg(site.latitude.toFixed(9)).arg(site.longitude.toFixed(9))
                       .arg(units.metersToAppSettingsVerticalDistanceUnits(site.altitude).toFixed(2)).arg(units.appSettingsVerticalDistanceUnitsString)
                       .arg(units.metersToAppSettingsVerticalDistanceUnits(site.antennaHeight).toFixed(4)).arg(units.appSettingsVerticalDistanceUnitsString)
                       .arg(units.metersToAppSettingsHorizontalDistanceUnits(site.accuracy).toFixed(2)).arg(units.appSettingsHorizontalDistanceUnitsString)
            }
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
                enabled: root.editable && !root._matches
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
                onActiveFocusChanged: if (!activeFocus) root._confirming = false
                onVisibleChanged: if (!visible) root._confirming = false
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

        GPSSiteSaveButton {
            id: baseSiteSave
            objectName: "rtkBaseSiteSave"
            settings: root.settings
            siteName: baseSiteName.text
            onSaveRequested: (name) => {
                if (root.settings.saveFixedBasePositionAsSite(name)) {
                    root._error = ""
                    baseSitePicker.currentIndex = baseSitePicker.find(name)
                    baseSiteName.clear()
                } else {
                    root._error = qsTr("Could not save the site. Check the fixed position and accuracy.")
                }
            }
        }

        GPSNoteLabel {
            objectName: "rtkBaseSiteSaveFailed"
            visible: root._error.length > 0 || baseSiteSave.full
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
