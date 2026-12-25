pragma ComponentBehavior: Bound

import QtQuick

import QGroundControl
import QGroundControl.Controls
import QGroundControl.GPS

/// Wrapping chips for RTCM message counts; ID 0 is unidentified.
Flow {
    id: root

    property list<rtcmMessageCount> messageCounts

    function _chipText(message: rtcmMessageCount): string {
        const id = message.messageId === 0 ? qsTr("unknown") : message.messageId
        const count = message.count.toFixed(0)
        const interval = message.intervalSeconds
        if (interval <= 0) {
            //: %1 is an RTCM message ID, %2 is the number received with that ID.
            return qsTr("%1 × %2").arg(id).arg(count)
        }
        const hz = Math.round(1 / interval)
        const rate = hz >= 2 ? qsTr("%1 Hz").arg(hz) : qsTr("every %1 s").arg(Math.max(1, Math.round(interval)))
        //: %1 is an RTCM message ID, %2 the count and %3 how often it arrives.
        return qsTr("%1 × %2, %3").arg(id).arg(count).arg(rate)
    }

    spacing: ScreenTools.defaultFontPixelWidth / 2

    QGCPalette { id: qgcPal }

    Repeater {
        // Keep the delegates when only counts and intervals change.
        model: root.messageCounts.length

        delegate: Rectangle {
            id: chip

            required property int index

            implicitWidth:  chipLabel.implicitWidth + ScreenTools.defaultFontPixelWidth * 1.2
            implicitHeight: chipLabel.implicitHeight + ScreenTools.defaultFontPixelHeight * 0.3
            radius:         implicitHeight / 2
            color:          qgcPal.windowCard
            border.color:   qgcPal.borderSubtle
            border.width:   1

            QGCLabel {
                id: chipLabel

                objectName:       "rtcmMessageLabel"
                anchors.centerIn: parent
                text:             chip.index >= 0 && chip.index < root.messageCounts.length ? root._chipText(root.messageCounts[chip.index]) : ""
                textFormat:       Text.PlainText
                font.pointSize:   ScreenTools.smallFontPointSize
            }
        }
    }
}
