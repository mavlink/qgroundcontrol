import QtQuick

import QGroundControl
import QGroundControl.Controls
import QGroundControl.PlanView

Item {
    id: _root

    property var planMasterController
    property string statusHint: ""

    property var _activeVehicle: QGroundControl.multiVehicleManager.activeVehicle
    property real _controllerProgressPct: planMasterController.missionController.progressPct

    signal toolbarButtonClicked()

    width: parent.width
    height: ScreenTools.toolbarHeight

    QGCPalette { id: qgcPal }

    ToolBarBackground {
        anchors.fill: parent
    }

    QGCToolBarButton {
        id: qgcButton
        objectName: "toolbar_qgcLogo"
        height: parent.height
        icon.source: "/res/QGCLogoFull.svg"
        logo: true
        onClicked: mainWindow.showToolSelectDialog()
    }

    QGCFlickable {
        id: toolsFlickable
        anchors.margins: ScreenTools.edgeMargin
        anchors.leftMargin: 0
        anchors.left: qgcButton.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        contentWidth: toolIndicators.width
        flickableDirection: Flickable.HorizontalFlick

        PlanToolBarIndicators {
            id: toolIndicators
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            planMasterController: _root.planMasterController
            statusHint: _root.statusHint
            onToolbarButtonClicked: _root.toolbarButtonClicked()
        }
    }

    // Small mission download progress bar
    Rectangle {
        id: progressBar
        anchors.left: parent.left
        anchors.leftMargin: _inset
        anchors.bottom: parent.bottom
        anchors.bottomMargin: ScreenTools.edgeMargin
        height: 4
        width: _controllerProgressPct * (parent.width - (_inset * 2))
        color: qgcPal.colorGreen
        visible: false

        // Clear of the background's rounded corners
        readonly property real _inset: ScreenTools.edgeMargin + ScreenTools.defaultBorderRadius

        onVisibleChanged: {
            if (visible) {
                largeProgressBar._userHide = false
            }
        }
    }

    // Large mission download progress bar
    Rectangle {
        id: largeProgressBar

        property bool _userHide: false
        property bool _showLargeProgress: progressBar.visible && !_userHide && qgcPal.globalTheme === QGCPalette.Light

        anchors.fill: parent
        anchors.margins: ScreenTools.edgeMargin
        radius: ScreenTools.defaultBorderRadius
        border.width: 1
        border.color: qgcPal.borderSubtle
        color: qgcPal.windowPanel
        visible: _showLargeProgress

        Rectangle {
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: _controllerProgressPct * parent.width
            radius: parent.radius
            color: qgcPal.colorGreen
        }

        QGCLabel {
            anchors.centerIn: parent
            text: qsTr("Syncing Mission")
            font.pointSize: ScreenTools.largeFontPointSize
            visible: _controllerProgressPct !== 1
        }

        QGCLabel {
            anchors.centerIn: parent
            text: qsTr("Done")
            font.pointSize: ScreenTools.largeFontPointSize
            visible: _controllerProgressPct === 1
        }

        QGCLabel {
            property real _margin: ScreenTools.defaultFontPixelWidth / 2

            anchors.margins: _margin
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            text: qsTr("Click anywhere to hide")
        }

        MouseArea {
            anchors.fill: parent
            onClicked: largeProgressBar._userHide = true
        }

        Connections {
            target: QGroundControl.multiVehicleManager
            function onActiveVehicleChanged(activeVehicle) { largeProgressBar._userHide = false }
        }
    }

    Timer {
        id: resetProgressTimer
        interval: 3000
        onTriggered: progressBar.visible = false
    }

    // Progress bar
    Connections {
        target: planMasterController.missionController

        function onProgressPctChanged(progressPct) {
            if (progressPct === 1) {
                if (_root.visible) {
                    resetProgressTimer.start()
                } else {
                    progressBar.visible = false
                }
            } else if (progressPct > 0) {
                progressBar.visible = true
            }
        }
    }
}
