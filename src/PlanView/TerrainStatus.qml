import QtQuick
import QtGraphs
// Qt defect, seen in Qt 6.12.1: QtGraphs creates its delegates from this module but doesn't declare that it depends on it.
// Without an import here the module isn't deployed, and the packaged app crashes when it creates a GraphsView.
import QtGraphs2D.impl // qmllint disable unused-imports

import QGroundControl
import QGroundControl.Controls

Rectangle {
    id:         root
    radius:     ScreenTools.defaultFontPixelWidth * 0.5
    color:      qgcPal.window
    opacity:    0.80
    clip:       true

    property var missionController

    signal setCurrentSeqNum(int seqNum)

    property real _margins:                 ScreenTools.defaultFontPixelWidth / 2
    property var  _visualItems:             missionController.visualItems
    property real _altRange:                _maxAMSLAltitude - _minAMSLAltitude
    property real _indicatorSpacing:        5
    property real _minAMSLAltitude:         isNaN(terrainProfile.minAMSLAlt) ? 0 : terrainProfile.minAMSLAlt
    property real _maxAMSLAltitude:         isNaN(terrainProfile.maxAMSLAlt) ? 100 : terrainProfile.maxAMSLAlt
    property real _missionTotalDistance:    missionController.missionProfileDistance > 0 ? missionController.missionProfileDistance : 100
    property var  _unitsConversion:         QGroundControl.unitsConversion

    QGCPalette { id: qgcPal }

    QGCLabel {
        id:                     titleLabel
        anchors.top:            parent.bottom
        width:                  parent.height
        font.pointSize:         ScreenTools.smallFontPointSize
        text:                   qsTr("Height AMSL (%1)").arg(_unitsConversion.appSettingsVerticalDistanceUnitsString)
        horizontalAlignment:    Text.AlignHCenter
        rotation:               -90
        transformOrigin:        Item.TopLeft
    }

    QGCFlickable {
        id:                 terrainProfileFlickable
        anchors.top:        parent.top
        anchors.bottom:     parent.bottom
        anchors.leftMargin: titleLabel.contentHeight
        anchors.left:       parent.left
        anchors.right:      parent.right
        clip:               true

        Item {
            height: terrainProfileFlickable.height
            width:  terrainProfileFlickable.width

            GraphsView {
                id:                 chart
                anchors.fill:       parent
                marginTop:          ScreenTools.defaultFontPixelHeight / 2  // Fixes top clipping problem
                marginRight:        ScreenTools.defaultFontPixelWidth * 2   // Prevents clipping last tick mark
                marginBottom:       -ScreenTools.defaultFontPixelHeight / 2 // For some reason you can't get rid of bottom margin by setting to 0
                marginLeft:         0

                theme: GraphsTheme {
                    colorScheme:                qgcPal.globalTheme === QGCPalette.Light ? GraphsTheme.ColorScheme.Light : GraphsTheme.ColorScheme.Dark
                    backgroundColor:            "transparent"
                    backgroundVisible:          false
                    plotAreaBackgroundColor:     qgcPal.window
                    grid.mainColor:             applyOpacity(qgcPal.textPrimary, 0.5)
                    grid.subColor:              applyOpacity(qgcPal.textPrimary, 0.3)
                    grid.mainWidth:             1
                    labelBackgroundVisible:     false
                    labelTextColor:             qgcPal.textPrimary
                    axisXLabelFont.family:      ScreenTools.fixedFontFamily
                    axisXLabelFont.pointSize:   ScreenTools.smallFontPointSize
                    axisYLabelFont.family:      ScreenTools.fixedFontFamily
                    axisYLabelFont.pointSize:   ScreenTools.smallFontPointSize
                }

                axisX: ValueAxis {
                    id:                         axisX
                    min:                        0
                    max:                        _axisXMax()
                    lineVisible:                true
                    tickInterval:               max > 0 ? max / 4 : 1
                    labelDecimals:              1
                }

                axisY: ValueAxis {
                    id:                         axisY
                    min:                        _axisYMin()
                    max:                        _axisYMax()
                    lineVisible:                true
                    tickInterval:               (max - min) > 0 ? (max - min) / 3 : 1
                    labelDecimals:              1
                }

                // The order of the LineSeries is important to work around nasty bugs in QtGraphs where series just don't display. If you put
                // terrain and flight first you end up with cases where flight doesn't display no matter what other sorts of workarounds you try.
                // Putting missing and collision first seems to prevent the problem.

                LineSeries {
                    id:         missingSeries
                    color:      "yellow"
                    width:      2
                }

                LineSeries {
                    id:         collisionSeries
                    color:      "red"
                    width:      flightSeries.width * 3
                }

                LineSeries {
                    id:         terrainSeries
                    color:      "green"
                    width:      2
                }

                LineSeries {
                    id:         flightSeries
                    color:      "orange"
                    width:      2
                }
            }

            TerrainProfile {
                id:                 terrainProfile
                x:                  chart.plotArea.x
                y:                  chart.plotArea.y
                height:             chart.plotArea.height
                visibleWidth:       chart.plotArea.width
                missionController:  root.missionController
                horizontalScale:    _unitsConversion.metersToAppSettingsHorizontalDistanceUnits(1)
                verticalScale:      _unitsConversion.metersToAppSettingsVerticalDistanceUnits(1)

                onProfileChanged:   terrainProfile.updateSeries(terrainSeries, flightSeries, missingSeries, collisionSeries)

                // One delegate per pass of every flown item (terrainProfile.chartPins), so
                // DO_JUMP loops repeat their markers along the distance axis
                Repeater {
                    model: terrainProfile.chartPins

                    Item {
                        id:             pinItem
                        anchors.fill:   parent
                        visible:        missionItem.specifiesCoordinate && !missionItem.standaloneCoordinate

                        readonly property var  missionItem:  modelData.item
                        readonly property real distance:     modelData.distance

                        Rectangle {
                            id:         simpleItem
                            height:     terrainProfile.height
                            width:      1
                            color:      qgcPal.textPrimary
                            x:          (pinItem.distance * terrainProfile.pixelsPerMeter)
                            visible:    missionItem.isSimpleItem || missionItem.isSingleItem

                            MissionItemIndexLabel {
                                anchors.horizontalCenter:   parent.horizontalCenter
                                anchors.bottom:             parent.bottom
                                small:                      true
                                checked:                    missionItem.isCurrentItem
                                label:                      missionItem.abbreviation.charAt(0)
                                index:                      missionItem.abbreviation !== "" ? -1 : missionItem.sequenceNumber
                                onClicked:                  root.setCurrentSeqNum(missionItem.sequenceNumber)
                            }
                        }

                        Rectangle {
                            id:         complexItemEntry
                            height:     terrainProfile.height
                            width:      1
                            color:      qgcPal.textPrimary
                            x:          (pinItem.distance * terrainProfile.pixelsPerMeter)
                            visible:    complexItem.visible

                            MissionItemIndexLabel {
                                anchors.horizontalCenter:   parent.horizontalCenter
                                anchors.bottom:             parent.bottom
                                small:                      true
                                checked:                    missionItem.isCurrentItem
                                index:                      missionItem.sequenceNumber
                                onClicked:                  root.setCurrentSeqNum(missionItem.sequenceNumber)
                            }
                        }

                        Rectangle {
                            id:         complexItemExit
                            height:     terrainProfile.height
                            width:      1
                            color:      qgcPal.textPrimary
                            x:          ((pinItem.distance + missionItem.complexDistance) * terrainProfile.pixelsPerMeter)
                            visible:    complexItem.visible

                            MissionItemIndexLabel {
                                anchors.horizontalCenter:   parent.horizontalCenter
                                anchors.bottom:             parent.bottom
                                small:                      true
                                checked:                    missionItem.isCurrentItem
                                index:                      missionItem.lastSequenceNumber
                                onClicked:                  root.setCurrentSeqNum(missionItem.sequenceNumber)
                            }
                        }

                        Rectangle {
                            id:             complexItem
                            anchors.bottom: parent.bottom
                            x:              (pinItem.distance * terrainProfile.pixelsPerMeter)
                            width:          complexItem.visible ? missionItem.complexDistance * terrainProfile.pixelsPerMeter : 0
                            height:         patternNameLabel.height
                            color:          "green"
                            opacity:        0.5
                            visible:        !missionItem.isSimpleItem && !missionItem.isSingleItem

                            QGCMouseArea {
                                anchors.fill:   parent
                                onClicked:      root.setCurrentSeqNum(missionItem.sequenceNumber)
                            }

                            QGCLabel {
                                id:                         patternNameLabel
                                anchors.horizontalCenter:   parent.horizontalCenter
                                text:                       complexItem.visible ? missionItem.patternName : ""
                            }
                        }
                    }
                }
            }
        }
    }

    // An endless (repeat = -1) DO_JUMP loop is graphed as a single round; flag that it repeats
    QGCLabel {
        anchors.top:        parent.top
        anchors.right:      parent.right
        anchors.margins:    _margins
        visible:            missionController && (missionController.endlessLoopTime > 0 || missionController.endlessLoopDistance > 0)
        text:               qsTr("∞ repeating")
        font.pointSize:     ScreenTools.smallFontPointSize
        color:              qgcPal.warningText
    }

    function applyOpacity(colorIn, opacity){
        return Qt.rgba(colorIn.r, colorIn.g, colorIn.b, opacity)
    }

    function _axisXMax() {
        return _unitsConversion.metersToAppSettingsHorizontalDistanceUnits(_missionTotalDistance)
    }

    function _axisYMin() {
        return _unitsConversion.metersToAppSettingsVerticalDistanceUnits(_minAMSLAltitude)
    }

    // QtGraphs divides by the range of an axis, so it must not be empty
    function _axisYMax() {
        return _unitsConversion.metersToAppSettingsVerticalDistanceUnits(Math.max(_maxAMSLAltitude, _minAMSLAltitude + 1))
    }

    Connections {
        target: _unitsConversion

        function onUnitsChanged() {
            axisX.max = Qt.binding(_axisXMax)
            axisY.min = Qt.binding(_axisYMin)
            axisY.max = Qt.binding(_axisYMax)
            terrainProfile.horizontalScale = _unitsConversion.metersToAppSettingsHorizontalDistanceUnits(1)
            terrainProfile.verticalScale = _unitsConversion.metersToAppSettingsVerticalDistanceUnits(1)
            terrainProfile.updateSeries(terrainSeries, flightSeries, missingSeries, collisionSeries)
        }
    }
}
