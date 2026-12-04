import QtQuick
import QtPositioning
import QtQuick.Layouts
import QtQuick.Controls
import QtQuick.Dialogs

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FactControls
import QGroundControl.VideoManager

Rectangle {
    id: photoVideoControl
    width: mainLayout.width + (_smallMargins * 2)
    height: mainLayout.height + (_smallMargins * 2)
    color: Qt.rgba(qgcPal.window.r, qgcPal.window.g, qgcPal.window.b, 0.5)
    radius: _margins
    visible: _camera.capturesVideo || _camera.capturesPhotos || _camera.hasTracking || _camera.hasVideoStream

    property real _margins: ScreenTools.defaultFontPixelHeight / 2
    property real _smallMargins: ScreenTools.defaultFontPixelWidth / 2
    property var _activeVehicle: globals.activeVehicle
    property var _cameraManager: _activeVehicle.cameraManager
    property var _camera: _cameraManager.currentCameraInstance
    property bool _cameraInPhotoMode: _camera.cameraMode === MavlinkCameraControlInterface.CAM_MODE_PHOTO || _camera.cameraMode === MavlinkCameraControlInterface.CAM_MODE_SURVEY
    property bool _cameraInVideoMode: !_cameraInPhotoMode
    property bool _videoCaptureIdle: _camera.captureVideoState === MavlinkCameraControlInterface.CaptureVideoStateIdle
    property bool _photoCaptureIdle: _camera.capturePhotosState === MavlinkCameraControlInterface.CapturePhotosStateIdle
    // The thermal stream on display may belong to another camera of the vehicle than the current one.
    property bool _thermalShown: QGroundControl.videoManager.hasThermal

    QGCPalette { id: qgcPal; colorGroupEnabled: enabled }

    DeadMouseArea { anchors.fill: parent }

    RowLayout {
        id: mainLayout
        anchors.margins: _smallMargins
        anchors.top: parent.top
        anchors.left: parent.left
        spacing: _margins

        ColumnLayout {
            Layout.fillHeight: true
            spacing: 0
            visible: _camera.hasZoom

            QGCLabel {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Zoom")
                font.pointSize: ScreenTools.smallFontPointSize
            }

            QGCSlider {
                objectName: "photoVideoControl_zoomSlider"
                Layout.alignment: Qt.AlignHCenter
                Layout.fillHeight: true
                orientation: Qt.Vertical
                to: 100
                from: 0
                value: _camera.zoomLevel
                live: true
                onMoved: _camera.zoomLevel = value
            }
        }

        ColumnLayout {
            spacing: _margins

            // Camera name
            QGCLabel {
                Layout.alignment: Qt.AlignHCenter
                text: _camera.modelName
                visible: _cameraManager.cameras.count > 1
            }

            // Photo/Video Mode Selector
            Rectangle {
                Layout.alignment: Qt.AlignHCenter
                width: ScreenTools.defaultFontPixelWidth * 10
                height: width / 2
                color: qgcPal.windowCard
                border.color: qgcPal.borderSubtle
                radius: height * 0.5
                visible: _camera.hasModes

                //-- Video Mode
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.height
                    height: parent.height
                    color: _cameraInVideoMode ? qgcPal.window : qgcPal.windowCard
                    radius: height * 0.5
                    anchors.left: parent.left
                    border.color: qgcPal.textPrimary
                    border.width: _cameraInPhotoMode ? 0 : 1

                    QGCColoredImage {
                        height: parent.height * 0.5
                        width: height
                        anchors.centerIn: parent
                        source: "/qmlimages/camera_video.svg"
                        fillMode: Image.PreserveAspectFit
                        sourceSize.height: height
                        color: _cameraInVideoMode ? qgcPal.colorGreen : qgcPal.textPrimary

                        MouseArea {
                            anchors.fill: parent
                            enabled: _cameraInPhotoMode ? _photoCaptureIdle : true
                            onClicked: _camera.setCameraModeVideo()
                        }
                    }
                }

                //-- Photo Mode
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.height
                    height: parent.height
                    color: _cameraInPhotoMode ? qgcPal.window : qgcPal.windowCard
                    radius: height * 0.5
                    anchors.right: parent.right
                    border.color: qgcPal.textPrimary
                    border.width: _cameraInPhotoMode ? 1 : 0

                    QGCColoredImage {
                        height: parent.height * 0.5
                        width: height
                        anchors.centerIn: parent
                        source: "/qmlimages/camera_photo.svg"
                        fillMode: Image.PreserveAspectFit
                        sourceSize.height: height
                        color: _cameraInPhotoMode ? qgcPal.colorGreen : qgcPal.textPrimary

                        MouseArea {
                            anchors.fill: parent
                            enabled: _cameraInVideoMode ? _videoCaptureIdle : true
                            onClicked: _camera.setCameraModePhoto()
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.alignment: Qt.AlignHCenter
                spacing: _smallMargins

                // Start/Stop Video button
                Rectangle {
                    id: videoCaptureButton
                    Layout.alignment: Qt.AlignHCenter
                    color: videoCaptureButtonPalette.windowCard
                    width: ScreenTools.defaultFontPixelWidth * 6
                    height: width
                    radius: width * 0.5
                    border.width: 1
                    border.color: videoCaptureButtonPalette.textSecondary
                    visible: (_camera.hasModes && _cameraInVideoMode) || (!_camera.hasModes && _camera.capturesVideo)
                    enabled: _camera.captureVideoState !== MavlinkCameraControlInterface.CaptureVideoStateDisabled

                    QGCPalette { id: videoCaptureButtonPalette; colorGroupEnabled: videoCaptureButton.enabled }

                    Rectangle {
                        anchors.centerIn: parent
                        anchors.alignWhenCentered: false // Prevents anchors.centerIn from snapping to integer coordinates, which can throw off centering.
                        color: videoCaptureButtonPalette.textSecondary
                        width: parent.width * 0.75
                        height: width
                        radius: width * 0.5
                    }

                    Rectangle {
                        anchors.centerIn: parent
                        anchors.alignWhenCentered: false // Prevents anchors.centerIn from snapping to integer coordinates, which can throw off centering.
                        width: parent.width * (_isCapturing ? 0.5 : 0.75)
                        height: width
                        radius: _isCapturing ? ScreenTools.defaultFontPixelWidth * 0.5 : width * 0.5
                        color: videoCaptureButtonPalette.videoCaptureButtonColor
                        border.width: 1
                        border.color: videoCaptureButtonPalette.textSecondary

                        property bool _isCapturing: _camera.captureVideoState === MavlinkCameraControlInterface.CaptureVideoStateCapturing
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: _camera.toggleVideoRecording()
                    }
                }

                QGCLabel {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Video")
                    font.pointSize: ScreenTools.smallFontPointSize
                    visible: videoCaptureButton.visible && photoCaptureButton.visible
                }

                // Record time
                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    color: _videoCaptureIdle ? "transparent" : videoCaptureButtonPalette.videoCaptureButtonColor
                    Layout.preferredWidth: videoRecordTime.width + (_smallMargins * 2)
                    Layout.preferredHeight: videoRecordTime.height
                    radius: _smallMargins
                    visible: videoCaptureButton.visible

                    // Video record time
                    QGCLabel {
                        id: videoRecordTime
                        anchors.leftMargin: _smallMargins
                        anchors.left: parent.left
                        anchors.top: parent.top
                        text: _videoCaptureIdle ? "00:00:00" : _camera.recordTimeStr
                    }
                }

                Item {
                    Layout.alignment: Qt.AlignHCenter
                    width: 1
                    height: 1
                    visible: videoCaptureButton.visible && photoCaptureButton.visible
                }

                // Take Photo button
                Rectangle {
                    id: photoCaptureButton
                    objectName: "photoVideoControl_photoCaptureButton"
                    Layout.alignment: Qt.AlignHCenter
                    color: photoCaptureButtonPalette.windowCard
                    width: ScreenTools.defaultFontPixelWidth * 6
                    height: width
                    radius: width * 0.5
                    border.width: 1
                    border.color: photoCaptureButtonPalette.textSecondary
                    visible: (_camera.hasModes && _cameraInPhotoMode) || (!_camera.hasModes && (_camera.hasVideoStream || _camera.capturesPhotos))
                    enabled: _camera.capturePhotosState !== MavlinkCameraControlInterface.CapturePhotosStateDisabled

                    QGCPalette { id: photoCaptureButtonPalette; colorGroupEnabled: photoCaptureButton.enabled }

                    Rectangle {
                        anchors.centerIn: parent
                        anchors.alignWhenCentered: false // Prevents anchors.centerIn from snapping to integer coordinates, which can throw off centering.
                        color: photoCaptureButtonPalette.textSecondary
                        width: parent.width * 0.75
                        height: width
                        radius: width * 0.5
                    }

                    Rectangle {
                        anchors.centerIn: parent
                        anchors.alignWhenCentered: false // Prevents anchors.centerIn from snapping to integer coordinates, which can throw off centering.
                        width: parent.width * (_isCapturing ? 0.5 : 0.75)
                        height: width
                        radius: _isCapturing ? ScreenTools.defaultFontPixelWidth * 0.5 : width * 0.5
                        color: photoCaptureButtonPalette.photoCaptureButtonColor
                        border.width: 1
                        border.color: photoCaptureButtonPalette.textSecondary

                        property bool _isCapturing: _camera.capturePhotosState === MavlinkCameraControlInterface.CapturePhotosStateCapturingSinglePhoto ||
                                                        _camera.capturePhotosState === MavlinkCameraControlInterface.CapturePhotosStateCapturingMultiplePhotos
                    }

                    MouseArea {
                        anchors.fill: parent
                        onClicked: {
                            if (_camera.capturePhotosState === MavlinkCameraControlInterface.CapturePhotosStateCapturingMultiplePhotos) {
                                _camera.stopTakePhoto()
                            } else if (_camera.capturePhotosState === MavlinkCameraControlInterface.CapturePhotosStateIdle) {
                                _camera.takePhoto()
                            }
                        }
                    }
                }

                QGCLabel {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Photo")
                    font.pointSize: ScreenTools.smallFontPointSize
                    visible: videoCaptureButton.visible && photoCaptureButton.visible
                }

                // Capture count
                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    color: _photoCaptureIdle ? "transparent" : photoCaptureButtonPalette.photoCaptureButtonColor
                    Layout.preferredWidth: photoCaptureCount.width + (_smallMargins * 2)
                    Layout.preferredHeight: photoCaptureCount.height
                    radius: _smallMargins
                    visible: photoCaptureButton.visible

                    // Photo capture count
                    QGCLabel {
                        id: photoCaptureCount
                        anchors.leftMargin: _smallMargins
                        anchors.left: parent.left
                        anchors.top: parent.top
                        text: _activeVehicle ? ('00000' + _activeVehicle.cameraTriggerPoints.count).slice(-5) : "00000"
                    }
                }
            }

            //-- Status Information
            ColumnLayout {
                id: statusInfo

                // Not the labels' own visible: under a hidden parent it reads false, and the column would stay hidden.
                readonly property bool _storageReady: _camera.storageStatus === MavlinkCameraControlInterface.STORAGE_READY
                readonly property bool _batteryReported: _camera.batteryRemaining >= 0

                Layout.alignment: Qt.AlignHCenter
                spacing: 0
                visible: _storageReady || _batteryReported

                QGCLabel {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Free: ") + _camera.storageFreeStr
                    font.pointSize: ScreenTools.defaultFontPointSize
                    visible: statusInfo._storageReady
                }

                QGCLabel {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Battery: ") + _camera.batteryRemainingStr
                    font.pointSize: ScreenTools.defaultFontPointSize
                    visible: statusInfo._batteryReported
                }
            }

            ColumnLayout {
                id: trackingControls
                Layout.alignment: Qt.AlignHCenter
                spacing: 0
                visible: _camera.hasTracking

                Rectangle {
                    Layout.alignment: Qt.AlignHCenter
                    color: _camera.trackingEnabled ? qgcPal.colorRed : qgcPal.windowCard
                    Layout.preferredWidth: ScreenTools.defaultFontPixelWidth * 6
                    Layout.preferredHeight: Layout.preferredWidth
                    border.color: qgcPal.textPrimary
                    border.width: 3

                    QGCColoredImage {
                        height: parent.height * 0.5
                        width: height
                        anchors.centerIn: parent
                        source: "/qmlimages/TrackingIcon.svg"
                        fillMode: Image.PreserveAspectFit
                        sourceSize.height: height
                        color: qgcPal.textPrimary

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                _camera.trackingEnabled = !_camera.trackingEnabled;
                                if (!_camera.trackingEnabled) {
                                    _camera.stopTracking()
                                }
                            }
                        }
                    }
                }

                QGCLabel {
                    Layout.alignment: Qt.AlignHCenter
                    text: qsTr("Camera Tracking")
                    font.pointSize: ScreenTools.smallFontPointSize
                }
            }

            QGCColoredImage {
                Layout.alignment: Qt.AlignHCenter
                source: "/res/gear-black.svg"
                mipmap: true
                Layout.preferredHeight: ScreenTools.defaultFontPixelHeight * 1.5
                Layout.preferredWidth: Layout.preferredHeight
                sourceSize.height: Layout.preferredHeight
                color: qgcPal.textPrimary
                fillMode: Image.PreserveAspectFit

                QGCMouseArea {
                    fillItem: parent
                    onClicked: settingsDialogFactory.open()
                }
            }
        }

        QGCPopupDialogFactory {
            id: settingsDialogFactory

            dialogComponent: settingsDialogComponent
        }

        Component {
            id: settingsDialogComponent

            QGCPopupDialog {
                title: qsTr("Settings")
                buttons: Dialog.Close

                property bool _multipleMavlinkCameras: _cameraManager.cameras.count > 1
                property bool _multipleMavlinkCameraStreams: _camera.streamLabels.length > 1
                property bool _cameraStorageSupported: _camera.storageStatus !== MavlinkCameraControlInterface.STORAGE_NOT_SUPPORTED

                ColumnLayout {
                    spacing: _margins

                    GridLayout {
                        id: gridLayout
                        flow: GridLayout.TopToBottom
                        rows: dynamicRows + _camera.activeSettings.length

                        property int dynamicRows: 8

                        // Camera definition groups: room between their background and content, and below them
                        readonly property real cameraGroupPadding: ScreenTools.defaultFontPixelWidth
                        readonly property real cameraGroupSpacing: ScreenTools.defaultFontPixelHeight / 2

                        // Group of the camera definition entry at index, undefined if none
                        function cameraGroupAt(index) {
                            return index < _camera.activeSettings.length ? _camera.elementInfo(_camera.activeSettings[index]).group : undefined
                        }

                        // First column
                        QGCLabel {
                            text: qsTr("Camera")
                            visible: _multipleMavlinkCameras
                            onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
                        }

                        QGCLabel {
                            text: qsTr("Video Stream")
                            visible: _multipleMavlinkCameraStreams
                            onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
                        }

                        QGCLabel {
                            text: qsTr("Thermal View Mode")
                            visible: _thermalShown
                            onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
                        }

                        QGCLabel {
                            text: qsTr("Blend Opacity")
                            visible: _thermalShown && _camera.thermalMode === MavlinkCameraControlInterface.THERMAL_BLEND
                            onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
                        }

                        // Mavlink Camera Protocol active settings
                        Repeater {
                            id: cameraLabelRepeater
                            model: _camera.activeSettings

                            QGCLabel {
                                id: settingLabel

                                property var _element: _camera.elementInfo(modelData)
                                property bool _isText: _element.type === "text"
                                property bool _isGroup: _element.type === "group"
                                property bool _isFullWidth: _isText || _isGroup
                                property bool _inGroup: _element.group !== undefined
                                property bool _isGroupEnd: _inGroup && gridLayout.cameraGroupAt(index + 1) !== _element.group

                                // Bottom of the last row shown of this group, which is made of the entries after it
                                function _groupBottom() {
                                    let bottom = y + height
                                    // The rows are created one at a time: look again once all of them are there
                                    if (cameraLabelRepeater.count + cameraControlRepeater.count < 2 * _camera.activeSettings.length) {
                                        return bottom
                                    }
                                    for (let i = index + 1; i < _camera.activeSettings.length; i++) {
                                        if (_camera.elementInfo(_camera.activeSettings[i]).group !== modelData) {
                                            break
                                        }
                                        const label = cameraLabelRepeater.itemAt(i)
                                        const control = cameraControlRepeater.itemAt(i)
                                        if (label && label.visible) {
                                            bottom = Math.max(bottom, label.y + label.height)
                                        }
                                        if (control && control.visible) {
                                            bottom = Math.max(bottom, control.y + control.height)
                                        }
                                    }
                                    return bottom
                                }

                                text: _isText ? _element.text : (_isGroup ? _element.title : _camera.getFact(modelData).shortDescription)
                                // A camera definition text or group title spans both columns and wraps to their width
                                Layout.columnSpan: _isFullWidth ? 2 : 1
                                Layout.fillWidth: _isFullWidth
                                Layout.preferredWidth: _isFullWidth ? 0 : -1
                                // A group without a title takes no room
                                Layout.preferredHeight: _isGroup && _element.title === "" ? 0 : -1
                                // Keeps a group's content off the edges of its background, and the next row off the group
                                Layout.leftMargin: _isGroup || _inGroup ? gridLayout.cameraGroupPadding : 0
                                Layout.rightMargin: _isFullWidth && (_isGroup || _inGroup) ? gridLayout.cameraGroupPadding : 0
                                // Without a title the row spacing below the group's empty row already adds to the padding
                                Layout.topMargin: !_isGroup ? 0 : (_element.title === "" ? Math.max(0, gridLayout.cameraGroupPadding - gridLayout.rowSpacing)
                                                                                         : gridLayout.cameraGroupPadding)
                                Layout.bottomMargin: _isGroupEnd ? gridLayout.cameraGroupPadding + gridLayout.cameraGroupSpacing : 0
                                wrapMode: _isFullWidth ? Text.WordWrap : Text.NoWrap
                                font.bold: _isGroup || (_isText && _element.bold)
                                font.pointSize: !_isText || _element.size === "default" ? ScreenTools.defaultFontPointSize
                                              : (_element.size === "small" ? ScreenTools.smallFontPointSize : ScreenTools.largeFontPointSize)
                                horizontalAlignment: !_isText || _element.align === "left" ? Text.AlignLeft
                                                   : (_element.align === "center" ? Text.AlignHCenter : Text.AlignRight)

                                // Camera definition group: the background behind its title and rows. As a child of the
                                // title it is drawn under the rows that come after it.
                                Rectangle {
                                    readonly property real _padding: gridLayout.cameraGroupPadding
                                    // Padding above the content, the first row of a group without a title coming after the row spacing
                                    readonly property real _top: settingLabel._isGroup && settingLabel._element.title === "" ? gridLayout.rowSpacing - _padding : -_padding

                                    visible: settingLabel._isGroup
                                    z: -1
                                    // Across the whole grid, the title being inset by the padding
                                    x: -_padding
                                    y: _top
                                    width: gridLayout.width
                                    height: settingLabel._groupBottom() - settingLabel.y - _top + _padding
                                    radius: settingLabel._isGroup && settingLabel._element.radius >= 0 ? settingLabel._element.radius : ScreenTools.defaultBorderRadius
                                    color: settingLabel._isGroup && settingLabel._element.color !== "" ? settingLabel._element.color : qgcPal.windowInset
                                }
                            }
                        }

                        QGCLabel {
                            text: qsTr("Photo Mode")
                            visible: _camera.capturesPhotos
                            onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
                        }

                        QGCLabel {
                            text: qsTr("Photo Interval (seconds)")
                            visible: _camera.capturesPhotos && _camera.photoCaptureMode === MavlinkCameraControlInterface.PHOTO_CAPTURE_TIMELAPSE
                            onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
                        }

                        QGCLabel {
                            text: qsTr("Reset Camera Defaults")
                            onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
                        }

                        QGCLabel {
                            text: qsTr("Storage")
                            visible: _cameraStorageSupported
                            onVisibleChanged: gridLayout.dynamicRows += visible ? 1 : -1
                        }

                        // Second column
                        QGCComboBox {
                            Layout.fillWidth: true
                            sizeToContents: true
                            model: _cameraManager.cameraLabels
                            currentIndex: _cameraManager.currentCamera
                            visible: _multipleMavlinkCameras
                            onActivated: (index) => { _cameraManager.currentCamera = index }
                        }

                        QGCComboBox {
                            Layout.fillWidth: true
                            sizeToContents: true
                            model: _camera.streamLabels
                            currentIndex: _camera.currentStream
                            visible: _multipleMavlinkCameraStreams
                            onActivated: (index) => { _camera.currentStream = index }
                        }

                        QGCComboBox {
                            Layout.fillWidth: true
                            sizeToContents: true
                            model: [ qsTr("Off"), qsTr("Blend"), qsTr("Full"), qsTr("Picture In Picture") ]
                            currentIndex: _camera.thermalMode
                            visible: _thermalShown
                            onActivated: (index) => { _camera.thermalMode = index }
                        }

                        QGCSlider {
                            Layout.fillWidth: true
                            to: 100
                            from: 0
                            value: _camera.thermalOpacity
                            live: true
                            visible: _thermalShown && _camera.thermalMode === MavlinkCameraControlInterface.THERMAL_BLEND
                            onValueChanged: _camera.thermalOpacity = value
                        }

                        // Mavlink Camera Protocol active settings
                        Repeater {
                            id: cameraControlRepeater
                            model: _camera.activeSettings

                            RowLayout {
                                id: settingRow
                                Layout.fillWidth: true
                                // Keeps a group's content off the edges of its background, and the next row off the group
                                Layout.rightMargin: _inGroup ? gridLayout.cameraGroupPadding : 0
                                Layout.bottomMargin: _isGroupEnd ? gridLayout.cameraGroupPadding + gridLayout.cameraGroupSpacing : 0
                                spacing: ScreenTools.defaultFontPixelWidth

                                // A camera definition text or group title has its row to itself in the first column
                                visible: !_isText && !_isGroup

                                property string _name: modelData
                                property var _action: _camera.elementInfo(modelData)
                                property bool _isText: _action.type === "text"
                                property bool _isGroup: _action.type === "group"
                                property bool _isAction: _action.type === "action"
                                property bool _isParameter: _action.type === "parameter"
                                property var _fact: _isParameter || _isAction ? _camera.getFact(modelData) : null
                                property bool _isBool: _isParameter && _fact.typeIsBool
                                property bool _isCombo: _isParameter && !_isBool && _fact.enumStrings.length > 0
                                property bool _isSlider: _isParameter && _fact && !isNaN(_fact.increment)
                                property bool _isEdit: _isParameter && !_isBool && !_isSlider && _fact.enumStrings.length < 1
                                property bool _isReadOnly: _fact && _fact.readOnly
                                property bool _actionPending: _isAction && _camera.pendingActions.indexOf(modelData) !== -1
                                property bool _inGroup: _action.group !== undefined
                                property bool _isGroupEnd: _inGroup && gridLayout.cameraGroupAt(index + 1) !== _action.group

                                // Camera definition action: a button for each value
                                Repeater {
                                    model: settingRow._isAction ? settingRow._action.buttons : []

                                    QGCButton {
                                        Layout.fillWidth: true
                                        text: modelData.label
                                        enabled: !settingRow._actionPending
                                        checked: settingRow._action.highlight && settingRow._fact.rawValue == modelData.value
                                        onClicked: {
                                            if (modelData.confirm) {
                                                actionPromptFactory.open({
                                                    title: modelData.confirmTitle !== "" ? modelData.confirmTitle : settingRow._action.description,
                                                    text: modelData.confirmText,
                                                    acceptButtonText: modelData.confirmYes,
                                                    rejectButtonText: modelData.confirmNo,
                                                    buttonIndex: index
                                                })
                                            } else {
                                                _camera.triggerAction(settingRow._name, index)
                                            }
                                        }
                                    }
                                }

                                QGCPopupDialogFactory {
                                    id: actionPromptFactory

                                    dialogComponent: actionPromptComponent
                                }

                                Component {
                                    id: actionPromptComponent

                                    QGCSimpleMessageDialog {
                                        property int buttonIndex: -1

                                        buttons: Dialog.Yes | Dialog.No
                                        onAccepted: _camera.triggerAction(settingRow._name, buttonIndex)
                                    }
                                }

                                FactComboBox {
                                    Layout.fillWidth: true
                                    sizeToContents: true
                                    fact: parent._fact
                                    indexModel: false
                                    visible: parent._isCombo
                                    enabled: !parent._isReadOnly
                                }
                                FactTextField {
                                    Layout.fillWidth: true
                                    fact: parent._fact
                                    visible: parent._isEdit
                                    enabled: !parent._isReadOnly
                                }
                                QGCSlider {
                                    Layout.fillWidth: true
                                    to: parent._fact ? parent._fact.max : 1
                                    from: parent._fact ? parent._fact.min : 0
                                    stepSize: parent._fact ? parent._fact.increment : 0
                                    visible: parent._isSlider
                                    enabled: !parent._isReadOnly
                                    live: false
                                    property bool initialized: false

                                    onValueChanged: {
                                        if (!initialized || !parent._isSlider) {
                                            return
                                        }
                                        parent._fact.value = value
                                    }

                                    Component.onCompleted: {
                                        if (parent._fact) {
                                            value = parent._fact.value
                                        }
                                        initialized = true
                                    }
                                }
                                QGCCheckBoxSlider {
                                    checked: parent._fact ? parent._fact.value : false
                                    visible: parent._isBool
                                    enabled: !parent._isReadOnly
                                    onClicked: parent._fact.value = checked ? 1 : 0
                                }
                            }
                        }

                        QGCComboBox {
                            Layout.fillWidth: true
                            sizeToContents: true
                            model: [ qsTr("Single"), qsTr("Time Lapse") ]
                            currentIndex: _camera.photoCaptureMode
                            visible: _camera.capturesPhotos
                            onActivated: (index) => { _camera.photoCaptureMode = index }
                        }

                        QGCSlider {
                            Layout.fillWidth: true
                            to: 60
                            from: 1
                            stepSize: 1
                            value: _camera.photoLapse
                            displayValue: true
                            live: true
                            visible: _camera.capturesPhotos && _camera.photoCaptureMode === MavlinkCameraControlInterface.PHOTO_CAPTURE_TIMELAPSE
                            onValueChanged: _camera.photoLapse = value
                        }

                        QGCButton {
                            Layout.fillWidth: true
                            text: qsTr("Reset")
                            onClicked: resetPrompt.open()
                            MessageDialog {
                                id: resetPrompt
                                title: qsTr("Reset Camera to Factory Settings")
                                text: qsTr("Confirm resetting all settings?")
                                buttons: MessageDialog.Yes | MessageDialog.No

                                onButtonClicked: function (button, role) {
                                    switch (button) {
                                    case MessageDialog.Yes:
                                        _camera.resetSettings()
                                        resetPrompt.close()
                                        break;
                                    case MessageDialog.No:
                                        resetPrompt.close()
                                        break;
                                    }
                                }
                            }
                        }

                        QGCButton {
                            Layout.fillWidth: true
                            text: qsTr("Format")
                            visible: _cameraStorageSupported
                            onClicked: formatPrompt.open()
                            MessageDialog {
                                id: formatPrompt
                                title: qsTr("Format Camera Storage")
                                text: qsTr("Confirm erasing all files?")
                                buttons: MessageDialog.Yes | MessageDialog.No

                                onButtonClicked: function (button, role) {
                                    switch (button) {
                                    case MessageDialog.Yes:
                                        _camera.formatCard()
                                        formatPrompt.close()
                                        break;
                                    case MessageDialog.No:
                                        formatPrompt.close()
                                        break;
                                    }
                                }
                            }
                        }
                    }

                    VideoDisplaySettingsGroup {
                        visible: _camera.hasVideoStream
                    }
                }
            }
        }
    }
}
