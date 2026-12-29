pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.AnalyzeView
import QGroundControl.Controls
import QGroundControl.GPS

/// Charts the recent solutions of the ground station's GNSS receivers and records what they send.
AnalyzePage {
    id: root

    property GPSReceiver mainReceiver: QGroundControl.gpsManager.receiver
    property GPSReceiver positionReceiver: QGroundControl.gpsManager.positionReceiver
    /// The receiver to show first; one in use by default.
    property GPSReceiver initialReceiver
    /// Open at the satellites rather than at the top.
    property bool showSatellites: false

    pageComponent: historyComponent
    pageDescription: qsTr("Shows how the ground station's GNSS receiver has performed over the last minutes and the satellites it receives, and records its data.")
    allowPopout: true

    // The controls this page is made of use it.
    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    Component {
        id: historyComponent

        QGCFlickable {
            id: page
            objectName: "gnssPage"

            readonly property bool _positionReceiverUsed: root.positionReceiver.hasReceiver || !root.positionReceiver.solutionHistory.empty
            readonly property bool _mainReceiverUsed: root.mainReceiver.hasReceiver || !root.mainReceiver.solutionHistory.empty
            /// The index of the chosen receiver, or -1.
            property int _choice: [root.mainReceiver, root.positionReceiver].indexOf(root.initialReceiver)
            readonly property int _receiverIndex: page._choice >= 0 ? page._choice : (page._positionReceiverUsed && !page._mainReceiverUsed ? 1 : 0)
            readonly property GPSReceiver receiver: page._receiverIndex === 1 ? root.positionReceiver : root.mainReceiver
            readonly property GPSSolutionHistory history: page.receiver.solutionHistory
            readonly property list<int> _ranges: [5, 10, 30]
            readonly property int seconds: page._ranges[rangePicker.currentIndex] * 60
            property int tick: 0
            property real cursorAgo: -1
            /// Keeps the satellites in view while the page takes its layout, until the user scrolls.
            property bool _followsSatellites: root.showSatellites
            readonly property gpsSolutionReading _reading: page._readingAt(page.tick, page.cursorAgo)
            readonly property real _metersFactor: page._metersFactorFor(QGroundControl.unitsConversion.appSettingsHorizontalDistanceUnitsString)

            /// Passing the unit's name makes a binding follow a change of units.
            function _metersFactorFor(unit: string): real {
                return QGroundControl.unitsConversion.metersToAppSettingsHorizontalDistanceUnits(1)
            }

            function _scrollToSatellites(): void {
                if (page._followsSatellites && satellites.visible) {
                    page.contentY = Math.max(0, Math.min(satellites.y, page.contentHeight - page.height))
                }
            }

            /// The reading under the cursor, or the latest. Passing the tick makes a binding follow it.
            function _readingAt(tick: int, cursorAgo: real): gpsSolutionReading {
                return page.history.at(Math.max(0, cursorAgo))
            }

            function _fixName(fixType: int): string {
                const fact = page.receiver.facts.fixType
                return fact.enumStrings[fact.enumValues.indexOf(fixType)] ?? ""
            }

            function _distanceText(distance: real): string {
                const decimals = distance > 0 ? Math.max(0, Math.min(3, 1 - Math.floor(Math.log10(distance)))) : 0
                //: %1 is a distance and %2 its unit
                return qsTr("%1 %2").arg(distance.toLocaleString(Qt.locale(), "f", decimals)).arg(QGroundControl.unitsConversion.appSettingsHorizontalDistanceUnitsString)
            }

            function _rateText(bytes: real): string {
                return qsTr("%1/s").arg(QGroundControl.bigSizeToString(Math.round(bytes)))
            }

            function _signalText(signal: real): string {
                return qsTr("%1 dB-Hz").arg(Math.round(signal))
            }

            /// @a text of a value, or a dash for one that is not known.
            function _known(value: real, text: var): string {
                return isNaN(value) ? "–" : text(value)
            }

            width: root.availableWidth
            height: root.availableHeight
            contentWidth: width
            contentHeight: content.height
            clip: true
            onMovementStarted: page._followsSatellites = false
            onSecondsChanged: page.cursorAgo = -1
            onReceiverChanged: page.cursorAgo = -1
            onHeightChanged: page._scrollToSatellites()
            onContentHeightChanged: page._scrollToSatellites()

            component Chart: GPSHistoryChart {
                history: page.history
                seconds: page.seconds
                tick: page.tick
                cursorAgo: page.cursorAgo
                onCursorMoved: secondsAgo => page.cursorAgo = secondsAgo
            }

            Timer {
                interval: 1000
                repeat: true
                running: page.visible
                onTriggered: page.tick++
            }

            ColumnLayout {
                id: content

                width: page.width
                spacing: ScreenTools.defaultFontPixelHeight

                Flow {
                    Layout.fillWidth: true
                    spacing: ScreenTools.defaultFontPixelWidth * 2

                    LabelledComboBox {
                        objectName: "gnssReceiverPicker"
                        visible: page._positionReceiverUsed
                        label: qsTr("Receiver")
                        model: [qsTr("GNSS receiver"), qsTr("Position receiver")]
                        currentIndex: page._receiverIndex
                        onActivated: index => page._choice = index
                    }

                    LabelledComboBox {
                        id: rangePicker
                        label: qsTr("Time")
                        model: page._ranges.map(minutes => qsTr("%n min", "", minutes))
                        currentIndex: 1
                        onActivated: index => currentIndex = index
                    }

                    GPSButton {
                        objectName: "gnssClearHistory"
                        Layout.fillWidth: false
                        text: qsTr("Clear")
                        enabled: !page.history.empty
                        onClicked: page.history.clear()
                    }
                }

                GPSNoteLabel {
                    objectName: "gnssNoHistory"
                    visible: page.history.empty
                    text: page.receiver.hasReceiver ? qsTr("Waiting for the receiver's first position report.")
                                                    : qsTr("Connect a GNSS receiver in the application settings to see its history.")
                }

                GPSFixTimeline {
                    objectName: "gnssFixChart"
                    visible: !page.history.empty
                    history: page.history
                    title: qsTr("Receiver Fix")
                    valueText: page._reading.fixType > 0 ? page._fixName(page._reading.fixType) : "–"
                    fixName: page._fixName
                    seconds: page.seconds
                    tick: page.tick
                    cursorAgo: page.cursorAgo
                    onCursorMoved: secondsAgo => page.cursorAgo = secondsAgo
                }

                GridLayout {
                    Layout.fillWidth: true
                    visible: !page.history.empty
                    columns: page.width >= ScreenTools.defaultFontPixelWidth * 90 ? 2 : 1
                    columnSpacing: ScreenTools.defaultFontPixelWidth * 2
                    rowSpacing: content.spacing
                    uniformCellWidths: true

                    Chart {
                        objectName: "gnssAccuracyChart"
                        title: qsTr("Horizontal accuracy")
                        metric: GPSSolutionHistory.Accuracy
                        logarithmic: true
                        unitFactor: page._metersFactor
                        format: page._distanceText
                        valueText: page._known(page._reading.accuracyMeters * page._metersFactor, page._distanceText)
                    }

                    Chart {
                        objectName: "gnssSatellitesChart"
                        title: qsTr("Satellites used")
                        metric: GPSSolutionHistory.SatellitesUsed
                        format: count => count.toLocaleString(Qt.locale(), "f", Number.isInteger(count) ? 0 : 1)
                        valueText: page._known(page._reading.satellitesUsed, format)
                    }

                    Chart {
                        objectName: "gnssSignalChart"
                        title: qsTr("Mean signal of the satellites used")
                        metric: GPSSolutionHistory.SignalStrength
                        fromZero: false
                        format: page._signalText
                        valueText: page._known(page._reading.signalDbHz, page._signalText)
                    }

                    Chart {
                        objectName: "gnssCorrectionsChart"
                        title: qsTr("Corrections selected for vehicles")
                        metric: GPSSolutionHistory.CorrectionRate
                        minimumTop: 100
                        format: page._rateText
                        valueText: page._known(page._reading.correctionBytesPerSecond, page._rateText)
                    }
                }

                QGCGroupBox {
                    id: satellites
                    objectName: "gnssSatellites"
                    Layout.fillWidth: true
                    heading: qsTr("Satellites")
                    visible: page.receiver.facts.telemetryAvailable && page.receiver.facts.constellations.length > 0
                    onYChanged: page._scrollToSatellites()

                    GPSSatelliteView {
                        facts: page.receiver.facts
                    }
                }

                GPSRecordings {
                    receiver: page.receiver
                }
            }
        }
    }
}
