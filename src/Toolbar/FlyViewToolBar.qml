import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlyView

Item {
    required property var guidedValueSlider

    id:     control
    width:  parent.width
    height: ScreenTools.toolbarHeight

    property var    _activeVehicle:     QGroundControl.multiVehicleManager.activeVehicle
    property bool   _communicationLost: _activeVehicle ? _activeVehicle.vehicleLinkManager.communicationLost : false
    property color  _mainStatusBGColor: qgcPal.brandPrimary
    property real   _panelMargin:       ScreenTools.defaultFontPixelWidth * 1.5
    property var    _guidedController:  globals.guidedControllerFlyView

    function dropMainStatusIndicatorTool(showMessages = false) {
        mainStatusIndicator.dropMainStatusIndicator(showMessages);
    }

    QGCPalette { id: qgcPal }

    QGCFlickable {
        anchors.fill:       parent
        contentWidth:       toolBarLayout.width
        interactive:        contentWidth - width > 1    // Otherwise it takes touches on the map between the panels
        flickableDirection: Flickable.HorizontalFlick

        // Status color on the left, constant opacity below the controls and a quick fade to a more transparent middle
        ToolBarBackground {
            id:                 background
            anchors.fill:       toolBarLayout
            border.width:       0

            property color  _controlsColor: qgcPal.windowTransparent
            property color  _middleColor:   guidedActionConfirm.visible ? _controlsColor : Qt.alpha(qgcPal.window, 0.25)
            // Ends before the left panel does. Without a stretch of plain color between the two fades, a bright line shows where they meet.
            property real   _statusColorWidth: _activeVehicle ? mainStatusLayout.width : qgcButton.width
            property real   _fadeWidth:     Math.min(ScreenTools.defaultFontPixelHeight * 2, centerPanel.width / 2)

            function _stop(toolBarX) {
                return Math.max(0, Math.min((toolBarX - x) / width, 1))
            }

            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: Qt.alpha(_mainStatusBGColor, background._controlsColor.a) }
                GradientStop { position: background._stop(background._statusColorWidth); color: background._controlsColor }
                GradientStop { position: background._stop(centerPanel.x); color: background._controlsColor }
                GradientStop { position: background._stop(centerPanel.x + background._fadeWidth); color: background._middleColor }
                GradientStop { position: background._stop(rightPanel.x - background._fadeWidth); color: background._middleColor }
                GradientStop { position: background._stop(rightPanel.x); color: background._controlsColor }
            }
        }

        Row {
            id:         toolBarLayout
            height:     parent.height
            spacing:    0

            Item {
                id:     leftPanel
                width:  Math.max(leftPanelLayout.implicitWidth, mainStatusLayout.width - mainStatusIndicator.width + mainStatusIndicator.badgesWidth)
                height: parent.height

                RowLayout {
                    id:         leftPanelLayout
                    height:     parent.height
                    // Without status text the flight mode is as far from the vehicle icon as the icon is from the Q button
                    spacing:    ScreenTools.defaultFontPixelWidth * (mainStatusIndicator.showText ? 2 : 1)

                    RowLayout {
                        id:         mainStatusLayout
                        height:     parent.height
                        spacing:    0

                        QGCToolBarButton {
                            id:                 qgcButton
                            objectName:         "toolbar_qgcLogo"
                            Layout.fillHeight:  true
                            icon.source:        "/res/QGCLogoFull.svg"
                            logo:               true
                            onClicked:          mainWindow.showToolSelectDialog()
                        }

                        MainStatusIndicator {
                            id:                 mainStatusIndicator
                            objectName:         "toolbar_mainStatusIndicator"
                            Layout.fillHeight:  true
                        }
                    }

                    QGCButton {
                        id:         disconnectButton
                        text:       qsTr("Disconnect")
                        onClicked:  _activeVehicle.closeVehicle()
                        visible:    _activeVehicle && _communicationLost
                    }

                    FlightModeIndicator {
                        objectName:         "toolbar_flightModeIndicator"
                        Layout.fillHeight:  true
                        visible:            _activeVehicle
                    }
                }
            }
            Item {
                id:     centerPanel
                // center panel takes up all remaining space in toolbar between left and right panels
                width:  Math.max(guidedActionConfirm.visible ? guidedActionConfirm.width + (_panelMargin * 2) : _panelMargin, control.width - (leftPanel.width + rightPanel.width))
                height: parent.height

                GuidedActionConfirm {
                    id:                         guidedActionConfirm
                    height:                     parent.height
                    anchors.horizontalCenter:   parent.horizontalCenter
                    guidedController:           control._guidedController
                    guidedValueSlider:          control.guidedValueSlider
                    messageDisplay:             guidedActionMessageDisplay
                }
            }

            Item {
                id:     rightPanel
                width:  flyViewIndicators.width
                height: parent.height

                FlyViewToolBarIndicators {
                    id:     flyViewIndicators
                    height: parent.height
                }
            }
        }
    }

    // The guided action message display is outside of the GuidedActionConfirm control so that it doesn't end up as
    // part of the Flickable
    Rectangle {
        id:                         guidedActionMessageDisplay
        anchors.top:                control.bottom
        anchors.topMargin:          _margins
        x:                          control.mapFromItem(guidedActionConfirm.parent, guidedActionConfirm.x, 0).x + (guidedActionConfirm.width - guidedActionMessageDisplay.width) / 2
        width:                      messageLabel.contentWidth + (_margins * 2)
        height:                     messageLabel.contentHeight + (_margins * 2)
        color:                      qgcPal.windowTransparent
        radius:                     ScreenTools.defaultBorderRadius
        visible:                    guidedActionConfirm.visible

        QGCLabel {
            id:         messageLabel
            x:          _margins
            y:          _margins
            width:      ScreenTools.defaultFontPixelWidth * 30
            wrapMode:   Text.WordWrap
            text:       guidedActionConfirm.message
        }

        PropertyAnimation {
            id:         messageOpacityAnimation
            target:     guidedActionMessageDisplay
            property:   "opacity"
            from:       1
            to:         0
            duration:   500
        }

        Timer {
            id:             messageFadeTimer
            interval:       4000
            onTriggered:    messageOpacityAnimation.start()
        }
    }

    ParameterDownloadProgress {
        anchors.fill: parent
    }
}
