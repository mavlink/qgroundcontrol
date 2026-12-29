pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtPositioning

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

import "GPSDuration.js" as Duration

/// Averages a receiver's RTK fixed position and saves it as a base site.
ColumnLayout {
    id: root

    required property GPSSiteAveraging averaging
    property RTKSettings settings: QGroundControl.settingsManager.rtkSettings
    property bool showCoordinates: true
    /// The receiver can be set up as a base at the saved site.
    property bool canStartBase: false
    /// There is a position to average, or an average or problem to show.
    readonly property bool needed: root.averaging.available || root.averaging.state !== GPSSiteAveraging.Idle || root.averaging.problem.length > 0
    readonly property bool _averaging: root.averaging.state === GPSSiteAveraging.Averaging
    readonly property bool _complete: root.averaging.state === GPSSiteAveraging.Complete
    readonly property bool _saved: root.averaging.savedSite.length > 0
    readonly property geoCoordinate _position: root.averaging.position

    signal startBaseRequested(string site)

    function _heightText(meters: real): string {
        return QGroundControl.unitsConversion.metersToAppSettingsVerticalDistanceUnitsString(meters, 2)
    }

    on_PositionChanged: siteSave.invalidateConfirmation()

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    spacing: ScreenTools.defaultFontPixelHeight / 4

    QGCPalette { id: averagingPalette; colorGroupEnabled: root.enabled }

    GPSNoteLabel {
        objectName: "gpsSiteAveragingProblem"
        visible: text.length > 0
        warning: true
        text: root.averaging.problem
    }

    GPSNoteLabel {
        objectName: "gpsSiteAveragingStatus"
        visible: text.length > 0
        text: {
            if (root._averaging) {
                return qsTr("Averaging the RTK position: %1 of %2. Keep the antenna still.")
                           .arg(Duration.format(root.averaging.elapsedSeconds)).arg(Duration.format(root.averaging.durationSeconds))
            }
            if (root._saved) {
                return startBase.visible ? qsTr("Saved as “%1”. Leave the antenna in place to use this receiver as the base.").arg(root.averaging.savedSite)
                                         : qsTr("Saved as “%1”. To start a base from it, select Fixed position and use this site.").arg(root.averaging.savedSite)
            }
            return root._complete ? qsTr("Averaging complete. Enter a name to save this position as a base site.") : ""
        }
    }

    ProgressBar {
        objectName: "gpsSiteAveragingProgress"
        Accessible.name: qsTr("Averaging")
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 0
        // Qt Quick's Basic style uses these roles for the fill and track.
        palette.dark: averagingPalette.accent
        palette.midlight: averagingPalette.borderSubtle
        visible: root._averaging
        value: root.averaging.elapsedSeconds / root.averaging.durationSeconds
    }

    GPSWrappingRow {
        objectName: "gpsSiteLatitude"
        visible: root._complete && root.showCoordinates
        label: qsTr("Latitude")
        labelText: visible ? root._position.latitude.toFixed(9) : ""
    }

    GPSWrappingRow {
        objectName: "gpsSiteLongitude"
        visible: root._complete && root.showCoordinates
        label: qsTr("Longitude")
        labelText: visible ? root._position.longitude.toFixed(9) : ""
    }

    GPSWrappingRow {
        objectName: "gpsSiteHeight"
        visible: root._complete && root.showCoordinates
        label: qsTr("Ellipsoid height")
        labelText: visible ? root._heightText(root._position.altitude) : ""
    }

    GPSWrappingRow {
        objectName: "gpsSiteAccuracy"
        visible: root._complete
        label: qsTr("Accuracy")
        labelText: visible ? root._heightText(root.averaging.accuracy) : ""
    }

    QGCTextField {
        id: siteName
        objectName: "gpsSiteName"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: root._complete && !root._saved
        maximumLength: RTKSettings.MaxBaseSiteNameLength
        placeholderText: qsTr("Site name")
        onVisibleChanged: {
            if (!visible) {
                clear()
            }
        }
    }

    GPSNoteLabel {
        objectName: "gpsSiteNotice"
        visible: siteName.visible && (siteSave.replacing || siteSave.full)
        warning: true
        text: siteSave.full ? qsTr("The site list is full. Delete a site to save this one.") : qsTr("Saving will replace the site with this name.")
    }

    GPSSiteSaveButton {
        id: siteSave
        objectName: "gpsSiteSave"
        settings: root.settings
        siteName: siteName.text
        visible: siteName.visible
        onSaveRequested: (name) => root.averaging.save(name)
    }

    GPSButton {
        id: startBase
        objectName: "gpsSiteStartBase"
        visible: root._saved && root.canStartBase && root.settings.baseSiteNames.includes(root.averaging.savedSite)
        text: qsTr("Start base at this site")
        onClicked: root.startBaseRequested(root.averaging.savedSite)
    }

    GPSField {
        label: qsTr("Averaging time")
        visible: startAveraging.visible

        QGCComboBox {
            id: averagingTime
            objectName: "gpsSiteAveragingTime"

            readonly property list<int> minutes: [1, 5, 15, 60]

            Layout.fillWidth: true
            Layout.minimumWidth: 0
            model: minutes.map(minute => qsTr("%n min", "", minute))
        }
    }

    GPSButton {
        id: startAveraging
        objectName: "gpsSiteAveragingStart"
        // An unsaved position is discarded first, so that a slip cannot replace it.
        visible: root.averaging.available && !cancelAveraging.visible
        text: qsTr("Average position for a base site")
        onClicked: root.averaging.start(60 * averagingTime.minutes[averagingTime.currentIndex])
    }

    GPSButton {
        id: cancelAveraging
        objectName: "gpsSiteAveragingCancel"
        visible: root._averaging || (root._complete && !root._saved)
        text: root._averaging ? qsTr("Cancel") : qsTr("Discard position")
        onClicked: root.averaging.cancel()
    }
}
