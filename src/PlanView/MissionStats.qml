import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

import "PlanPanelLogic.js" as Logic

Rectangle {
    required property var planMasterController

    id: missionStats
    implicitWidth: mainLayout.implicitWidth + (_margins * 2)
    implicitHeight: mainLayout.implicitHeight + (_verticalMargins * 2)
    color: Qt.rgba(_windowColor.r, _windowColor.g, _windowColor.b, 0.8)

    property var _planMasterController: planMasterController
    property color _windowColor: QGroundControl.globalPalette.window
    property var _currentMissionItem: _planMasterController.missionController.currentPlanViewItem ///< Mission item to display status for

    property var missionItems: _controllerValid ? _planMasterController.missionController.visualItems : undefined
    property real missionPlannedDistance: _controllerValid ? _planMasterController.missionController.missionPlannedDistance : NaN
    property real missionTime: _controllerValid ? _planMasterController.missionController.missionTime : 0
    property real missionMaxTelemetry: _controllerValid ? _planMasterController.missionController.missionMaxTelemetry : NaN
    property real missionMinGradient: _controllerValid ? _planMasterController.missionController.missionMinGradient : NaN
    property real missionMaxGradient: _controllerValid ? _planMasterController.missionController.missionMaxGradient : NaN
    property bool _controllerValid: _planMasterController !== undefined && _planMasterController !== null

    property bool _currentMissionItemValid: _currentMissionItem && _currentMissionItem !== undefined && _currentMissionItem !== null
    property bool _currentItemIsVTOLTakeoff: _currentMissionItemValid && _currentMissionItem.command == 84
    property bool _forwardFlightVehicle: _controllerValid && (_planMasterController.controllerVehicle.fixedWing || _planMasterController.controllerVehicle.vtol)
    property bool _missionValid: missionItems !== undefined

    property real _labelToValueSpacing: ScreenTools.defaultFontPixelWidth / 2
    property real _pairSpacing: ScreenTools.defaultFontPixelWidth
    property real _rowSpacing: ScreenTools.isMobile ? 1 : 0
    property real _distance: _currentMissionItemValid ? _currentMissionItem.distance : NaN
    property real _elapsedTime: _currentMissionItemValid ? _currentMissionItem.timeFromStart : NaN
    // distanceFromStart is 0 for items off the flight path, which only the time tells apart from the start
    property real _cumulativeDistance: isNaN(_elapsedTime) ? NaN : _currentMissionItem.distanceFromStart
    property real _altDifference: _currentMissionItemValid ? _currentMissionItem.altDifference : NaN
    property real _azimuth: _currentMissionItemValid ? _currentMissionItem.azimuth : NaN
    property real _heading: _currentMissionItemValid ? _currentMissionItem.missionVehicleYaw : NaN
    property real _missionPlannedDistance: _missionValid ? missionPlannedDistance : NaN
    property real _missionMaxTelemetry: _missionValid ? missionMaxTelemetry : NaN
    property real _missionTime: _missionValid ? missionTime : 0
    property int _batteryChangePoint: _controllerValid ? _planMasterController.missionController.batteryChangePoint : -1
    property int _batteriesRequired: _controllerValid ? _planMasterController.missionController.batteriesRequired : -1
    property bool _batteryInfoAvailable: _batteryChangePoint >= 0 || _batteriesRequired >= 0
    property real _gradient: _currentMissionItemValid && _currentMissionItem.distance > 0 ?
                                                    (_currentItemIsVTOLTakeoff ?
                                                         0 : (Math.atan(_currentMissionItem.altDifference / _currentMissionItem.distance) * (180.0/Math.PI)))
                                                  : NaN

    property string _distanceText: _distanceString()
    property string _cumulativeDistanceText: _cumulativeDistanceString()
    property string _elapsedTimeText: isNaN(_elapsedTime) ? "-.-" : Logic.formatDuration(_elapsedTime)
    property string _altDifferenceText: _altDifferenceString()
    property string _gradientText: isNaN(_gradient) ? "-.-" : _gradient.toFixed(0) + qsTr(" deg")
    property string _azimuthText: isNaN(_azimuth) ? "-.-" : Math.round(_azimuth) % 360
    property string _headingText: isNaN(_heading) ? "-.-" : Math.round(_heading) % 360
    property string _missionPlannedDistanceText: isNaN(_missionPlannedDistance) ? "-.-" : QGroundControl.unitsConversion.metersToAppSettingsHorizontalDistanceUnits(_missionPlannedDistance).toFixed(0) + " " + QGroundControl.unitsConversion.appSettingsHorizontalDistanceUnitsString
    property string _missionMaxTelemetryText: isNaN(_missionMaxTelemetry) ? "-.-" : QGroundControl.unitsConversion.metersToAppSettingsHorizontalDistanceUnits(_missionMaxTelemetry).toFixed(0) + " " + QGroundControl.unitsConversion.appSettingsHorizontalDistanceUnitsString
    property string _gradientRangeText: isNaN(missionMinGradient) ? "-.-" : qsTr("%1 / %2 deg").arg(Math.round(missionMinGradient)).arg(Math.round(missionMaxGradient))
    property string _batteriesRequiredText: _batteriesRequired < 0 ? qsTr("N/A") : _batteriesRequired

    readonly property real _margins: ScreenTools.defaultFontPixelWidth
    readonly property real _verticalMargins: _margins / 2

    function _distanceString() {
        return isNaN(_distance) ? "-.-" : QGroundControl.unitsConversion.metersToAppSettingsHorizontalDistanceUnitsString(_distance)
    }

    function _altDifferenceString() {
        return isNaN(_altDifference) ? "-.-" : QGroundControl.unitsConversion.metersToAppSettingsVerticalDistanceUnitsString(_altDifference)
    }

    function _cumulativeDistanceString() {
        return isNaN(_cumulativeDistance) ? "-.-" : QGroundControl.unitsConversion.metersToAppSettingsHorizontalDistanceUnitsString(_cumulativeDistance)
    }

    component HeaderLabel: QGCLabel {
        Layout.bottomMargin: ScreenTools.smallFontPixelHeight / 3
        font.pointSize: ScreenTools.smallFontPointSize
    }

    // The grid's column spacing on both sides of the spacer is part of the gap
    component PairSpacer: Item {
        Layout.preferredWidth: _pairSpacing - (_labelToValueSpacing * 2)
    }

    component ValueLabel: QGCLabel {
        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
        font.pointSize: ScreenTools.smallFontPointSize
    }

    QGCFlickable {
        anchors.margins: _margins
        anchors.topMargin: _verticalMargins
        anchors.bottomMargin: _verticalMargins
        anchors.fill: parent
        flickableDirection: Flickable.HorizontalFlick
        contentWidth: mainLayout.implicitWidth

        RowLayout {
            id: mainLayout
            spacing: ScreenTools.defaultFontPixelWidth * 2

            GridLayout {
                Layout.alignment: Qt.AlignTop
                columns: 11
                rowSpacing: _rowSpacing
                columnSpacing: _labelToValueSpacing

                HeaderLabel {
                    text: qsTr("Selected Waypoint")
                    Layout.columnSpan: 11
                }

                ValueLabel { text: qsTr("Alt diff") }
                QGCLabel { text: _altDifferenceText }

                PairSpacer { }

                ValueLabel { text: qsTr("Azimuth") }
                QGCLabel { text: _azimuthText }

                PairSpacer { }

                ValueLabel { text: qsTr("Dist prev WP") }
                QGCLabel { text: _distanceText }

                PairSpacer { }

                ValueLabel { text: qsTr("Elapsed time") }
                QGCLabel { text: _elapsedTimeText }

                ValueLabel { text: qsTr("Gradient") }
                QGCLabel { text: _gradientText }

                PairSpacer { }

                ValueLabel { text: qsTr("Heading") }
                QGCLabel { text: _headingText }

                PairSpacer { }

                ValueLabel { text: qsTr("Cumulative dist") }
                QGCLabel { text: _cumulativeDistanceText }
            }

            GridLayout {
                Layout.alignment: Qt.AlignTop
                columns: 5
                rowSpacing: _rowSpacing
                columnSpacing: _labelToValueSpacing

                HeaderLabel {
                    text: qsTr("Total Mission")
                    Layout.columnSpan: 5
                }

                ValueLabel { text: qsTr("Distance") }
                QGCLabel { text: _missionPlannedDistanceText }

                PairSpacer { }

                ValueLabel { text: qsTr("Max telem dist") }
                QGCLabel { text: _missionMaxTelemetryText }

                ValueLabel { text: qsTr("Time") }
                QGCLabel { text: Logic.formatDuration(_missionTime) }

                PairSpacer { visible: _forwardFlightVehicle }

                ValueLabel {
                    text: qsTr("WP gradient min/max")
                    visible: _forwardFlightVehicle
                }
                QGCLabel {
                    text: _gradientRangeText
                    visible: _forwardFlightVehicle
                }
            }

            GridLayout {
                Layout.alignment: Qt.AlignTop
                columns: 3
                rowSpacing: _rowSpacing
                columnSpacing: _labelToValueSpacing
                visible: _batteryInfoAvailable

                HeaderLabel {
                    text: qsTr("Battery")
                    Layout.columnSpan: 3
                }

                ValueLabel { text: qsTr("Batteries required") }
                QGCLabel { text: _batteriesRequiredText }
            }
        }
    }

    Connections {
        target: QGroundControl.unitsConversion

        function onUnitsChanged() {
            _distanceText = Qt.binding(_distanceString)
            _cumulativeDistanceText = Qt.binding(_cumulativeDistanceString)
            _altDifferenceText = Qt.binding(_altDifferenceString)
        }
    }
}
