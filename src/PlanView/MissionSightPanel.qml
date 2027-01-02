pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// How much of the mission the terrain hides from somebody at the planned home position
Rectangle {
    id: root

    required property MissionSight missionSight

    readonly property bool _ready: missionSight.status === MissionSight.Ready
    readonly property bool _somethingHidden: missionSight.hiddenFraction > 0
    readonly property int _uncheckedPercent: missionSight.uncheckedFraction > 0 ? Math.max(1, Math.round(missionSight.uncheckedFraction * 100)) : 0
    // Without it the result would look like that of the whole mission
    readonly property bool _uncheckedFirst: _uncheckedPercent >= 5 || (_uncheckedPercent > 0 && !_somethingHidden)
    readonly property var _unitsConversion: QGroundControl.unitsConversion
    readonly property real _spacing: ScreenTools.defaultFontPixelWidth
    readonly property real _fontSize: width < ScreenTools.defaultFontPixelWidth * 40 ? ScreenTools.smallFontPointSize : ScreenTools.defaultFontPointSize

    /// Text in a Flow. The spacing of a Flow also parts its rows, so most of the space to the next text is in the width.
    component FlowLabel: QGCLabel {
        width: Math.min(implicitWidth + (ScreenTools.defaultFontPixelWidth * 1.5), parent.width)
        font.pointSize: root._fontSize
        wrapMode: Text.WordWrap
    }

    // Rounded down, as trees and buildings that the terrain data does not have can only hide more
    function _hiddenText() {
        if (!_somethingHidden) {
            if (missionSight.useObstacles) {
                return qsTr("No obstruction found on the checked parts of the route.")
            }
            return _uncheckedFirst ? qsTr("Terrain hides nothing of the rest") : qsTr("Only the terrain was checked. It hides nothing from Home.")
        }
        const distance = Math.max(1, Math.floor(_unitsConversion.metersToAppSettingsHorizontalDistanceUnits(missionSight.hiddenDistance)))
        const length = distance + " " + _unitsConversion.appSettingsHorizontalDistanceUnitsString
        const percent = Math.floor(missionSight.hiddenFraction * 100)
        if (missionSight.useObstacles) {
            return percent < 1 ? qsTr("Estimated hidden distance: %1").arg(length) : qsTr("Estimated hidden from Home: %1% (%2)").arg(percent).arg(length)
        }
        if (percent < 1) {
            return qsTr("Hidden from Home: at least %1").arg(length)
        }
        return qsTr("Hidden from Home: at least %1% (%2)").arg(percent).arg(length)
    }

    // A hill much closer to home than to the vehicle asks for hundreds of meters. Most flights may not have more than
    // 120 m at all, so beyond that only another launch place helps.
    function _climbText() {
        const most = 120
        const climb = _unitsConversion.metersToAppSettingsVerticalDistanceUnits(Math.min(missionSight.climbNeeded, most))
        if (missionSight.climbNeeded > most) {
            return qsTr("Climb needed: more than %1").arg(Math.floor(climb) + " " + _unitsConversion.appSettingsVerticalDistanceUnitsString)
        }
        return qsTr("Climb needed: at least %1").arg(Math.ceil(climb) + " " + _unitsConversion.appSettingsVerticalDistanceUnitsString)
    }

    // Why there is no result
    function _messageText() {
        switch (missionSight.status) {
        case MissionSight.NoMission:
            return qsTr("Add waypoints to see what the terrain hides.")
        case MissionSight.NoTerrain:
            if (missionSight.useObstacles) {
                return missionSight.obstacleFolder.length === 0
                    ? qsTr("Choose a tree and building data folder in Plan View Settings.")
                    : qsTr("No result. Check tree and building coverage, terrain and Home altitude.")
            }
            return qsTr("Terrain or altitudes are not known here. Check the connection and the altitude of Home.")
        case MissionSight.TooLarge:
            return qsTr("The mission is too large to check.")
        }
        return qsTr("Checking...")
    }

    implicitHeight: content.implicitHeight + (_spacing * 2)
    color: qgcPal.windowTransparent

    QGCPalette { id: qgcPal }

    DeadMouseArea {
        anchors.fill: parent
    }

    QGCFlickable {
        id: flickable
        anchors.margins: root._spacing
        anchors.fill: parent
        contentHeight: content.height
        flickableDirection: Flickable.VerticalFlick

        Flow {
            id: content
            width: flickable.width - (root._spacing / 2)    // Without the scroll indicator
            spacing: root._spacing / 2

            FlowLabel {
                objectName: "planView_sightMessageLabel"
                text: root._messageText()
                visible: !root._ready
            }

            FlowLabel {
                objectName: "planView_sightUncheckedLabel"
                text: qsTr("Not checked: %1%").arg(root._uncheckedPercent)
                color: qgcPal.warningText
                visible: root._ready && root._uncheckedFirst
            }

            RowLayout {
                width: Math.min(implicitWidth + (root._spacing * 1.5), parent.width)
                spacing: root._spacing
                visible: root._ready

                Rectangle {
                    implicitWidth: ScreenTools.defaultFontPixelWidth * 3
                    implicitHeight: ScreenTools.defaultFontPixelHeight * 0.3
                    color: qgcPal.mapMissionHidden
                    visible: root._somethingHidden
                }

                QGCLabel {
                    objectName: "planView_sightHiddenLabel"
                    Layout.fillWidth: true
                    text: root._hiddenText()
                    font.pointSize: root._fontSize
                    wrapMode: Text.WordWrap
                }
            }

            FlowLabel {
                objectName: "planView_sightClimbLabel"
                text: root._climbText()
                visible: root._ready && root.missionSight.climbNeeded > 0
            }

            FlowLabel {
                objectName: "planView_sightUncheckedLabel"
                text: qsTr("Not checked: %1%").arg(root._uncheckedPercent)
                visible: root._ready && root._uncheckedPercent > 0 && !root._uncheckedFirst
            }

            // As easy to read as the result, which is worth little without it
            FlowLabel {
                objectName: "planView_sightNoteLabel"
                text: root.missionSight.useObstacles
                    ? qsTr("Includes mapped trees and buildings. Heights are estimates. Check the view on site.")
                    : qsTr("Trees and buildings near you can hide much more, so look around on site.")
                visible: root._ready
            }

            FlowLabel {
                objectName: "planView_sightLimitsLabel"
                text: qsTr("Radio quality, how far you can see and height limits are not checked.")
                font.pointSize: ScreenTools.smallFontPointSize
                color: qgcPal.textSecondary
                visible: root._ready
            }
        }
    }
}
