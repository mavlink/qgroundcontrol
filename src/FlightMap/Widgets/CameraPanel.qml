import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Everything about the camera, its gimbal and their video, a tab for each, for mainWindow.showIndicatorDrawer().
/// The Camera and Gimbal tabs are there while the active vehicle has one.
ToolIndicatorPage {
    id: root

    enum Tab { Camera, Gimbal, Video }

    property int initialTab: CameraPanel.Tab.Camera

    readonly property var _cameraManager: activeVehicle ? activeVehicle.cameraManager : null
    readonly property var _camera: _cameraManager ? _cameraManager.currentCameraInstance : null
    readonly property bool _gimbalAvailable: !!activeVehicle && !!activeVehicle.gimbalController.activeGimbal

    contentComponent: Component {
        ColumnLayout {
            QGCGroupBox {
                objectName: "cameraPanel"
                // One width for all tabs, so that their buttons stay in place
                Layout.minimumWidth: ScreenTools.defaultFontPixelWidth * 50
                showDividers: false
                // Not a binding: the group box resets an index whose tab isn't added yet
                Component.onCompleted: currentIndex = root.initialTab

                // In the order of the Tab enum
                QGCGroupBoxTab {
                    title: qsTr("Camera")
                    buttonObjectName: "cameraPanel_cameraTab"
                    tabVisible: !!root._camera

                    Loader {
                        objectName: "cameraPanel_cameraPage"
                        Layout.fillWidth: true
                        active: !!root._camera
                        sourceComponent: CameraPanelCameraPage { cameraManager: root._cameraManager }
                    }
                }

                QGCGroupBoxTab {
                    title: qsTr("Gimbal")
                    buttonObjectName: "cameraPanel_gimbalTab"
                    tabVisible: root._gimbalAvailable

                    Loader {
                        objectName: "cameraPanel_gimbalPage"
                        Layout.fillWidth: true
                        active: root._gimbalAvailable
                        sourceComponent: CameraPanelGimbalPage { activeVehicle: root.activeVehicle }
                    }
                }

                QGCGroupBoxTab {
                    title: qsTr("Video")
                    buttonObjectName: "cameraPanel_videoTab"

                    CameraPanelVideoPage {
                        objectName: "cameraPanel_videoPage"
                        Layout.fillWidth: true
                        camera: root._camera
                    }
                }
            }
        }
    }
}
