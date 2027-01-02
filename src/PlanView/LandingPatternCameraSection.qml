import QtQuick

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FactControls

/// Camera section of the landing pattern editors
Column {
    id: root

    required property var missionItem

    readonly property real _margin: ScreenTools.defaultFontPixelWidth / 2

    spacing: _margin
    visible: missionItem.stopPhotosSupported || missionItem.stopVideoSupported

    SectionHeader {
        id: sectionHeader

        anchors.left: parent.left
        anchors.right: parent.right
        text: qsTr("Camera")
    }

    Column {
        anchors.left: parent.left
        anchors.right: parent.right
        spacing: root._margin
        visible: sectionHeader.checked

        Item {
            width: 1
            height: root._margin
        }

        FactCheckBox {
            objectName: "landingPattern_stopTakingPhotos"
            text: fact.shortDescription
            fact: root.missionItem.stopTakingPhotos
            visible: root.missionItem.stopPhotosSupported
        }

        FactCheckBox {
            text: fact.shortDescription
            fact: root.missionItem.stopTakingVideo
            visible: root.missionItem.stopVideoSupported
        }
    }
}
