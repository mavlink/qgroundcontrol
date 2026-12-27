import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

ColumnLayout {
    spacing: _rowSpacing

    function saveSettings() {
        subEditConfig.firmware = firmwareTypeCombo.selectedFirmware
        if (firmwareTypeCombo.apmFirmwareSelected) {
            subEditConfig.vehicle = vehicleTypeCombo.selectedVehicle
            subEditConfig.firmwareVersion = apmFirmwareVersionCombo.currentText
        } else {
            subEditConfig.vehicle = MAVLinkEnums.MAV_TYPE_QUADROTOR
            subEditConfig.firmwareVersion = ""
        }
        subEditConfig.sendStatus = sendStatus.checked
        subEditConfig.apmStartFreshParams = apmStartFreshParams.checked
        subEditConfig.enableCamera = enableCamera.checked
        subEditConfig.enableGimbal = enableGimbal.checked
        subEditConfig.enableProximity = enableProximity.checked
        subEditConfig.enableADSB = enableADSB.checked
        subEditConfig.incrementVehicleId = incrementVehicleId.checked
        subEditConfig.homeLocation = homeLocationCombo.currentIndex
        subEditConfig.cameraCaptureVideo = cameraCaptureVideo.checked
        subEditConfig.cameraCaptureImage = cameraCaptureImage.checked
        subEditConfig.cameraHasModes = cameraHasModes.checked
        subEditConfig.cameraHasVideoStream = cameraHasVideoStream.checked
        // The stream type combo only applies when the camera advertises a video stream;
        // persist Disabled otherwise so a stale selection can't linger in settings.
        subEditConfig.videoStreamType = cameraHasVideoStream.checked ? videoStreamTypeCombo.currentIndex : 0
        subEditConfig.cameraCanCaptureImageInVideoMode = cameraCanCaptureImageInVideoMode.checked
        subEditConfig.cameraCanCaptureVideoInImageMode = cameraCanCaptureVideoInImageMode.checked
        subEditConfig.cameraHasBasicZoom = cameraHasBasicZoom.checked
        subEditConfig.cameraHasTrackingPoint = cameraHasTrackingPoint.checked
        subEditConfig.cameraHasTrackingRectangle = cameraHasTrackingRectangle.checked
        subEditConfig.cameraHasDefinition = cameraHasDefinition.checked
        subEditConfig.gimbalHasRollAxis = gimbalHasRollAxis.checked
        subEditConfig.gimbalHasPitchAxis = gimbalHasPitchAxis.checked
        subEditConfig.gimbalHasYawAxis = gimbalHasYawAxis.checked
        subEditConfig.gimbalHasYawFollow = gimbalHasYawFollow.checked
        subEditConfig.gimbalHasYawLock = gimbalHasYawLock.checked
        subEditConfig.gimbalHasRetract = gimbalHasRetract.checked
        subEditConfig.gimbalHasNeutral = gimbalHasNeutral.checked
    }

    Component.onCompleted: {
        let firmwareIndex = firmwareTypeCombo._firmwareValues.indexOf(subEditConfig.firmware)
        if (firmwareIndex < 0) {
            // Entries are ordered supported firmwares first, Generic last resort
            firmwareIndex = 0
        }
        firmwareTypeCombo.currentIndex = firmwareIndex
        vehicleTypeCombo.currentIndex = Math.max(vehicleTypeCombo._vehicleValues.indexOf(subEditConfig.vehicle), 0)
        apmFirmwareVersionCombo.currentIndex = Math.max(apmFirmwareVersionCombo.model.indexOf(subEditConfig.firmwareVersion), 0)
        videoStreamTypeCombo.currentIndex = subEditConfig.videoStreamType
        homeLocationCombo.currentIndex = subEditConfig.homeLocation
    }

    QGCCheckBoxSlider {
        id: sendStatus
        Layout.fillWidth: true
        text: qsTr("Send Status Text and Voice")
        checked: subEditConfig.sendStatus
    }

    QGCCheckBoxSlider {
        id: enableCamera
        Layout.fillWidth: true
        text: qsTr("Enable Camera")
        checked: subEditConfig.enableCamera
    }

    QGCCheckBoxSlider {
        id: enableGimbal
        Layout.fillWidth: true
        text: qsTr("Enable Gimbal")
        checked: subEditConfig.enableGimbal
    }

    QGCCheckBoxSlider {
        id: enableProximity
        Layout.fillWidth: true
        text: qsTr("Enable Proximity Sensors")
        checked: subEditConfig.enableProximity
    }

    QGCCheckBoxSlider {
        id: enableADSB
        Layout.fillWidth: true
        text: qsTr("Enable ADS-B Vehicles")
        checked: subEditConfig.enableADSB
    }

    QGCCheckBoxSlider {
        id: incrementVehicleId
        Layout.fillWidth: true
        text: qsTr("Increment Vehicle Id")
        checked: subEditConfig.incrementVehicleId
    }

    LabelledComboBox {
        id: firmwareTypeCombo
        Layout.fillWidth: true
        label: qsTr("Firmware Type")
        model: _firmwareEntries.map(entry => entry.name)

        readonly property var _firmwareEntries: {
            let entries = []
            if (QGroundControl.px4ProFirmwareSupported) {
                entries.push({ value: MAVLinkEnums.MAV_AUTOPILOT_PX4, name: qsTr("PX4 Pro") })
            }
            if (QGroundControl.apmFirmwareSupported) {
                entries.push({ value: MAVLinkEnums.MAV_AUTOPILOT_ARDUPILOTMEGA, name: qsTr("ArduPilot") })
            }
            if (QGroundControl.betaflightFirmwareSupported) {
                entries.push({ value: MAVLinkEnums.MAV_AUTOPILOT_BETAFLIGHT, name: qsTr("Betaflight") })
            }
            entries.push({ value: MAVLinkEnums.MAV_AUTOPILOT_GENERIC, name: qsTr("Generic MAVLink") })
            return entries
        }
        readonly property var _firmwareValues: _firmwareEntries.map(entry => entry.value)
        readonly property int selectedFirmware: currentIndex >= 0 ? _firmwareValues[currentIndex] : _firmwareValues[0]
        readonly property bool apmFirmwareSelected: selectedFirmware === MAVLinkEnums.MAV_AUTOPILOT_ARDUPILOTMEGA
    }

    LabelledComboBox {
        id: vehicleTypeCombo
        Layout.fillWidth: true
        label: qsTr("Vehicle Type")
        model: _vehicleEntries.map(entry => entry.name)
        visible: firmwareTypeCombo.apmFirmwareSelected

        readonly property var _vehicleEntries: [
            { value: MAVLinkEnums.MAV_TYPE_QUADROTOR, name: qsTr("ArduCopter") },
            { value: MAVLinkEnums.MAV_TYPE_FIXED_WING, name: qsTr("ArduPlane") },
            { value: MAVLinkEnums.MAV_TYPE_SUBMARINE, name: qsTr("ArduSub") },
            { value: MAVLinkEnums.MAV_TYPE_GROUND_ROVER, name: qsTr("ArduRover") }
        ]
        readonly property var _vehicleValues: _vehicleEntries.map(entry => entry.value)
        readonly property int selectedVehicle: _vehicleValues[Math.max(currentIndex, 0)]
    }

    LabelledComboBox {
        id: apmFirmwareVersionCombo
        Layout.fillWidth: true
        label: qsTr("Firmware Version")
        model: QGroundControl.mockLinkApmFirmwareVersions(vehicleTypeCombo.selectedVehicle)
        visible: firmwareTypeCombo.apmFirmwareSelected
    }

    LabelledComboBox {
        id: homeLocationCombo
        Layout.fillWidth: true
        label: qsTr("Home Location")
        model: [
            qsTr("PX4 SITL Default"),
            qsTr("ArduPilot SITL Default"),
            qsTr("Terrain Test")
        ]
    }

    QGCCheckBoxSlider {
        id: apmStartFreshParams
        Layout.fillWidth: true
        text: qsTr("Start With Fresh Firmware Parameters (Setup Required)")
        checked: subEditConfig.apmStartFreshParams
        visible: firmwareTypeCombo.apmFirmwareSelected

        onVisibleChanged: {
            if (!visible) {
                // Reset the model, not the view — an imperative write to checked
                // would sever its declarative binding
                subEditConfig.apmStartFreshParams = false
            }
        }
    }

    QGCGroupBox {
        Layout.fillWidth: true
        heading: qsTr("Camera Capabilities")
        visible: enableCamera.checked

        QGCCheckBoxSlider {
            id: cameraHasVideoStream
            Layout.fillWidth: true
            text: "CAMERA_CAP_FLAGS_HAS_VIDEO_STREAM"
            checked: subEditConfig.cameraHasVideoStream
            visible: enableCamera.checked
        }

        LabelledComboBox {
            id: videoStreamTypeCombo
            Layout.fillWidth: true
            label: qsTr("Served Video Stream")
            visible: enableCamera.checked && cameraHasVideoStream.checked
            model: [
                qsTr("Disabled"),
                qsTr("RTP/UDP H.264"),
                qsTr("RTP/UDP H.265"),
                qsTr("RTSP (H.264)"),
                qsTr("MPEG-TS (UDP)"),
                qsTr("MPEG-TS (TCP)")
            ]
        }

        QGCCheckBoxSlider {
            id: cameraCaptureVideo
            Layout.fillWidth: true
            text: "CAMERA_CAP_FLAGS_CAPTURE_VIDEO"
            checked: subEditConfig.cameraCaptureVideo
            visible: enableCamera.checked
        }

        QGCCheckBoxSlider {
            id: cameraCaptureImage
            Layout.fillWidth: true
            text: "CAMERA_CAP_FLAGS_CAPTURE_IMAGE"
            checked: subEditConfig.cameraCaptureImage
            visible: enableCamera.checked
        }

        QGCCheckBoxSlider {
            id: cameraHasModes
            Layout.fillWidth: true
            text: "CAMERA_CAP_FLAGS_HAS_MODES"
            checked: subEditConfig.cameraHasModes
            visible: enableCamera.checked
        }

        QGCCheckBoxSlider {
            id: cameraCanCaptureImageInVideoMode
            Layout.fillWidth: true
            text: "CAMERA_CAP_FLAGS_CAN_CAPTURE_IMAGE_IN_VIDEO_MODE"
            checked: subEditConfig.cameraCanCaptureImageInVideoMode
            visible: enableCamera.checked
        }

        QGCCheckBoxSlider {
            id: cameraCanCaptureVideoInImageMode
            Layout.fillWidth: true
            text: "CAMERA_CAP_FLAGS_CAN_CAPTURE_VIDEO_IN_IMAGE_MODE"
            checked: subEditConfig.cameraCanCaptureVideoInImageMode
            visible: enableCamera.checked
        }

        QGCCheckBoxSlider {
            id: cameraHasBasicZoom
            Layout.fillWidth: true
            text: "CAMERA_CAP_FLAGS_HAS_BASIC_ZOOM"
            checked: subEditConfig.cameraHasBasicZoom
            visible: enableCamera.checked
        }

        QGCCheckBoxSlider {
            id: cameraHasTrackingPoint
            Layout.fillWidth: true
            text: "CAMERA_CAP_FLAGS_HAS_TRACKING_POINT"
            checked: subEditConfig.cameraHasTrackingPoint
            visible: enableCamera.checked
        }

        QGCCheckBoxSlider {
            id: cameraHasTrackingRectangle
            Layout.fillWidth: true
            text: "CAMERA_CAP_FLAGS_HAS_TRACKING_RECTANGLE"
            checked: subEditConfig.cameraHasTrackingRectangle
            visible: enableCamera.checked
        }

        QGCCheckBoxSlider {
            id: cameraHasDefinition
            Layout.fillWidth: true
            text: qsTr("Camera definition file (exposure settings)")
            checked: subEditConfig.cameraHasDefinition
            visible: enableCamera.checked
        }
    }

    QGCGroupBox {
        Layout.fillWidth: true
        heading: qsTr("Gimbal Capabilities")
        visible: enableGimbal.checked

        QGCCheckBoxSlider {
            id: gimbalHasRollAxis
            Layout.fillWidth: true
            text: "GIMBAL_MANAGER_CAP_FLAGS_HAS_ROLL_AXIS"
            checked: subEditConfig.gimbalHasRollAxis
            visible: enableGimbal.checked
        }

        QGCCheckBoxSlider {
            id: gimbalHasPitchAxis
            Layout.fillWidth: true
            text: "GIMBAL_MANAGER_CAP_FLAGS_HAS_PITCH_AXIS"
            checked: subEditConfig.gimbalHasPitchAxis
            visible: enableGimbal.checked
        }

        QGCCheckBoxSlider {
            id: gimbalHasYawAxis
            Layout.fillWidth: true
            text: "GIMBAL_MANAGER_CAP_FLAGS_HAS_YAW_AXIS"
            checked: subEditConfig.gimbalHasYawAxis
            visible: enableGimbal.checked
        }

        QGCCheckBoxSlider {
            id: gimbalHasYawFollow
            Layout.fillWidth: true
            text: "GIMBAL_MANAGER_CAP_FLAGS_HAS_YAW_FOLLOW"
            checked: subEditConfig.gimbalHasYawFollow
            visible: enableGimbal.checked
        }

        QGCCheckBoxSlider {
            id: gimbalHasYawLock
            Layout.fillWidth: true
            text: "GIMBAL_MANAGER_CAP_FLAGS_HAS_YAW_LOCK"
            checked: subEditConfig.gimbalHasYawLock
            visible: enableGimbal.checked
        }

        QGCCheckBoxSlider {
            id: gimbalHasRetract
            Layout.fillWidth: true
            text: "GIMBAL_MANAGER_CAP_FLAGS_HAS_RETRACT"
            checked: subEditConfig.gimbalHasRetract
            visible: enableGimbal.checked
        }

        QGCCheckBoxSlider {
            id: gimbalHasNeutral
            Layout.fillWidth: true
            text: "GIMBAL_MANAGER_CAP_FLAGS_HAS_NEUTRAL"
            checked: subEditConfig.gimbalHasNeutral
            visible: enableGimbal.checked
        }
    }
}
