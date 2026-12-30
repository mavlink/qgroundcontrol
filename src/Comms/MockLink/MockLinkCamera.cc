#include "MockLinkCamera.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include <QtCore/QDateTime>
#include <QtCore/QLoggingCategory>
#include <QtCore/QtMath>

#include "MAVLinkLib.h"
#include "MAVLinkMessageInfo.h"
#include "MissionManager/MissionCommandTree.h"
#include "MockLink.h"
#include "MonotonicClock.h"
#include "QGCLoggingCategory.h"
#include "RuntimeScheduler.h"

QGC_LOGGING_CATEGORY(MockLinkCameraLog, "Comms.MockLink.MockLinkCamera")

MockLinkCamera::MockLinkCamera(MockLink* mockLink, bool captureVideo, bool captureImage, bool hasModes, bool hasVideoStream, bool canCaptureImageInVideoMode,
                               bool canCaptureVideoInImageMode, bool hasBasicZoom, bool hasTrackingPoint, bool hasTrackingRectangle,
                               MockConfiguration::CameraThermalStream thermalStream, bool hasDefinition)
    : _mockLink(mockLink)
    , _thermalStream(thermalStream)
{
    // Build capability flags from configuration
    uint32_t configuredFlags = 0;
    if (captureVideo) {
        configuredFlags |= CAMERA_CAP_FLAGS_CAPTURE_VIDEO;
    }
    if (captureImage) {
        configuredFlags |= CAMERA_CAP_FLAGS_CAPTURE_IMAGE;
    }
    if (hasModes) {
        configuredFlags |= CAMERA_CAP_FLAGS_HAS_MODES;
    }
    if (hasVideoStream) {
        configuredFlags |= CAMERA_CAP_FLAGS_HAS_VIDEO_STREAM;
    }
    if (canCaptureImageInVideoMode) {
        configuredFlags |= CAMERA_CAP_FLAGS_CAN_CAPTURE_IMAGE_IN_VIDEO_MODE;
    }
    if (canCaptureVideoInImageMode) {
        configuredFlags |= CAMERA_CAP_FLAGS_CAN_CAPTURE_VIDEO_IN_IMAGE_MODE;
    }
    if (hasBasicZoom) {
        configuredFlags |= CAMERA_CAP_FLAGS_HAS_BASIC_ZOOM;
    }
    if (hasTrackingPoint) {
        configuredFlags |= CAMERA_CAP_FLAGS_HAS_TRACKING_POINT;
    }
    if (hasTrackingRectangle) {
        configuredFlags |= CAMERA_CAP_FLAGS_HAS_TRACKING_RECTANGLE;
    }

    // Camera 1: full-featured with configurable flags
    _cameras[0].compId = MAV_COMP_ID_CAMERA;
    _cameras[0].capFlags = configuredFlags;
    _cameras[0].cameraMode = CAMERA_MODE_IMAGE;
    if ((configuredFlags & CAMERA_CAP_FLAGS_HAS_VIDEO_STREAM) && (configuredFlags & CAMERA_CAP_FLAGS_HAS_MODES)) {
        _cameras[0].cameraMode = CAMERA_MODE_VIDEO;
    }

    if (hasDefinition) {
        // The defaults of MockLink.Camera.Definition.xml
        const auto uint32Setting = [](const char* id, uint32_t value) {
            CameraSetting setting{id, MAV_PARAM_EXT_TYPE_UINT32, {}};
            memcpy(setting.value.data(), &value, sizeof(value));
            return setting;
        };
        const auto floatSetting = [](const char* id, float value) {
            CameraSetting setting{id, MAV_PARAM_EXT_TYPE_REAL32, {}};
            memcpy(setting.value.data(), &value, sizeof(value));
            return setting;
        };
        _cameras[0].settings = {uint32Setting("CAM_EXPMODE", 0),  floatSetting("CAM_SHUTTERSPD", 0.002f), uint32Setting("CAM_ISO", 200), floatSetting("CAM_EV", 0.0f),
                                uint32Setting("CAM_APERTURE", 1), uint32Setting("IMG_CONTRAST", 50),      uint32Setting("CAL_ID", 7)};
    }

    // Camera 2: photo-only (always CAPTURE_IMAGE only)
    _cameras[1].compId = MAV_COMP_ID_CAMERA2;
    _cameras[1].capFlags = CAMERA_CAP_FLAGS_CAPTURE_IMAGE;
    _cameras[1].cameraMode = CAMERA_MODE_IMAGE;

    switch (_thermalStream) {
    case MockConfiguration::CameraThermalStreamNone:
        break;
    case MockConfiguration::CameraThermalStreamSecondStream:
        _cameras[0].thermalStreamId = 2;
        break;
    case MockConfiguration::CameraThermalStreamSecondCamera:
        // As mavlink-camera-manager: each stream is the only one, with the id 1, of a camera component of its own
        _cameras[0].streamCount = 1;
        _cameras[1].capFlags |= CAMERA_CAP_FLAGS_HAS_VIDEO_STREAM;
        _cameras[1].streamCount = 1;
        _cameras[1].thermalStreamId = 1;
        _cameras[1].transmittedStreams = 0;
        break;
    }
}

MockLinkCamera::CameraState* MockLinkCamera::_findCamera(uint8_t compId)
{
    for (uint8_t i = 0; i < kNumCameras; i++) {
        if (_cameras[i].compId == compId) {
            return &_cameras[i];
        }
    }
    return nullptr;
}

void MockLinkCamera::setGimbalDeviceId(uint8_t compId, uint8_t gimbalDeviceId)
{
    QGCMutexLocker locker(_camerasMutex);
    if (CameraState* const cam = _findCamera(compId)) {
        cam->gimbalDeviceId = gimbalDeviceId;
    }
}

const char* MockLinkCamera::_imageCaptureStatusToString(uint8_t status)
{
    switch (status) {
    case ImageCaptureIdle:
        return "Idle";
    case ImageCaptureInProgress:
        return "InProgress";
    case ImageCaptureInterval:
        return "Interval";
    case ImageCaptureIntervalCapture:
        return "IntervalCapture";
    default:
        return "Unknown";
    }
}

void MockLinkCamera::sendCameraHeartbeats()
{
    QGCMutexLocker locker(_camerasMutex);
    for (uint8_t i = 0; i < kNumCameras; i++) {
        mavlink_message_t msg{};
        (void) mavlink_msg_heartbeat_pack_chan(
            _mockLink->vehicleId(), _cameras[i].compId, _mockLink->outgoingMavlinkChannel(), &msg, MAV_TYPE_CAMERA, MAV_AUTOPILOT_INVALID, 0, 0, MAV_STATE_ACTIVE);
        _mockLink->respondWithMavlinkMessage(msg);
    }
}

void MockLinkCamera::run10HzTasks()
{
    // Runs every 100ms (10Hz on worker thread). Reads and modifies camera state that main thread
    // also modifies via command handlers. Protect entire state check-and-update to maintain consistency.
    QGCMutexLocker locker(_camerasMutex);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    for (uint8_t i = 0; i < kNumCameras; i++) {
        CameraState* cam = &_cameras[i];

        // Check for single-shot capture completion (after 500ms)
        if (cam->singleShotStartMs > 0 && (now - cam->singleShotStartMs) >= 500) {
            cam->imagesCaptured++;
            cam->image_status = ImageCaptureIdle;
            cam->singleShotStartMs = 0;

            qCDebug(MockLinkCameraLog) << "Camera" << cam->compId << "single-shot complete, total:" << cam->imagesCaptured;
            _sendCameraImageCaptured(cam->compId);
        }

        // Interval capture: one image per interval
        if (cam->image_status == ImageCaptureInterval || cam->image_status == ImageCaptureIntervalCapture) {
            const qint64 intervalMs = static_cast<qint64>(cam->image_interval * 1000.0f);
            if ((now - cam->intervalLastCaptureMs) >= intervalMs) {
                cam->intervalLastCaptureMs = now;
                cam->imagesCaptured++;
                cam->image_status = ImageCaptureIntervalCapture;
                qCDebug(MockLinkCameraLog) << "Camera" << cam->compId << "interval capture, total:" << cam->imagesCaptured;
                _sendCameraImageCaptured(cam->compId);

                if (cam->intervalRemaining > 0 && --cam->intervalRemaining == 0) {
                    cam->image_status = ImageCaptureIdle;
                    cam->image_interval = 0.0f;
                    qCDebug(MockLinkCameraLog) << "Camera" << cam->compId << "interval capture complete";
                }
            } else {
                cam->image_status = ImageCaptureInterval;
            }
        }

        // Send periodic tracking image status (with simulated drift)
        if (cam->trackingMode != CAMERA_TRACKING_MODE_NONE && cam->trackingStatusIntervalUs > 0) {
            const qint64 intervalMs = (cam->trackingStatusIntervalUs + 999) / 1000;
            if (cam->trackingStatusLastSentMs == 0 || (now - cam->trackingStatusLastSentMs) >= intervalMs) {
                // Drift the tracked target in a figure-8 pattern around its anchor
                const double elapsed = static_cast<double>(now - cam->trackingStartMs) / 1000.0;
                const float driftX = 0.05f * static_cast<float>(qSin(elapsed * 0.7));
                const float driftY = 0.05f * static_cast<float>(qSin(elapsed * 1.1));

                if (cam->trackingMode == CAMERA_TRACKING_MODE_POINT) {
                    cam->trackPointX = std::clamp(cam->trackAnchorX + driftX, 0.0f, 1.0f);
                    cam->trackPointY = std::clamp(cam->trackAnchorY + driftY, 0.0f, 1.0f);
                } else {
                    const float halfW = (cam->trackRecBottomX - cam->trackRecTopX) / 2.0f;
                    const float halfH = (cam->trackRecBottomY - cam->trackRecTopY) / 2.0f;
                    const float cx = std::clamp(cam->trackAnchorX + driftX, halfW, 1.0f - halfW);
                    const float cy = std::clamp(cam->trackAnchorY + driftY, halfH, 1.0f - halfH);
                    cam->trackRecTopX = cx - halfW;
                    cam->trackRecTopY = cy - halfH;
                    cam->trackRecBottomX = cx + halfW;
                    cam->trackRecBottomY = cy + halfH;
                }

                _sendCameraTrackingImageStatus(cam->compId);
                cam->trackingStatusLastSentMs = now;
            }
        }
    }
}

bool MockLinkCamera::handleMavlinkMessage(const mavlink_message_t& msg)
{
    switch (msg.msgid) {
    case MAVLINK_MSG_ID_COMMAND_LONG:
        break;
    case MAVLINK_MSG_ID_PARAM_EXT_REQUEST_LIST:
    case MAVLINK_MSG_ID_PARAM_EXT_REQUEST_READ:
    case MAVLINK_MSG_ID_PARAM_EXT_SET:
        return _handleParamExt(msg);
    default:
        return false;
    }

    mavlink_command_long_t request{};
    mavlink_msg_command_long_decode(&msg, &request);

    // Check if this command targets a camera component
    if (request.target_component < MAV_COMP_ID_CAMERA || request.target_component > MAV_COMP_ID_CAMERA6) {
        return false;
    }

    const uint8_t targetCompId = request.target_component;

    if (request.command == MAV_CMD_REQUEST_MESSAGE) {
        return _handleRequestMessage(request, targetCompId);
    }

    return _handleCameraCommand(request, targetCompId);
}

bool MockLinkCamera::_handleParamExt(const mavlink_message_t& msg)
{
    uint8_t targetCompId = 0;
    QByteArray paramId;
    int16_t paramIndex = -1;
    mavlink_param_ext_set_t set{};
    switch (msg.msgid) {
    case MAVLINK_MSG_ID_PARAM_EXT_REQUEST_LIST:
        targetCompId = mavlink_msg_param_ext_request_list_get_target_component(&msg);
        break;
    case MAVLINK_MSG_ID_PARAM_EXT_REQUEST_READ: {
        mavlink_param_ext_request_read_t read{};
        mavlink_msg_param_ext_request_read_decode(&msg, &read);
        targetCompId = read.target_component;
        paramIndex = read.param_index;
        paramId = QByteArray(read.param_id, static_cast<qsizetype>(qstrnlen(read.param_id, sizeof(read.param_id))));
        break;
    }
    case MAVLINK_MSG_ID_PARAM_EXT_SET:
        mavlink_msg_param_ext_set_decode(&msg, &set);
        targetCompId = set.target_component;
        paramId = QByteArray(set.param_id, static_cast<qsizetype>(qstrnlen(set.param_id, sizeof(set.param_id))));
        break;
    default:
        return false;
    }
    if (targetCompId < MAV_COMP_ID_CAMERA || targetCompId > MAV_COMP_ID_CAMERA6) {
        return false;
    }

    QGCMutexLocker locker(_camerasMutex);
    CameraState* cam = _findCamera(targetCompId);
    if (!cam) {
        return true;
    }
    const auto count = static_cast<uint16_t>(cam->settings.size());

    if (msg.msgid == MAVLINK_MSG_ID_PARAM_EXT_REQUEST_LIST) {
        for (uint16_t i = 0; i < count; i++) {
            _sendParamExtValue(targetCompId, cam->settings.at(i), count, i);
        }
        return true;
    }

    qsizetype index = paramIndex;
    if (index < 0) {
        index = -1;
        for (qsizetype i = 0; i < cam->settings.size(); i++) {
            if (cam->settings.at(i).id == paramId) {
                index = i;
                break;
            }
        }
    }

    if (msg.msgid == MAVLINK_MSG_ID_PARAM_EXT_REQUEST_READ) {
        if ((index >= 0) && (index < cam->settings.size())) {
            _sendParamExtValue(targetCompId, cam->settings.at(index), count, static_cast<uint16_t>(index));
        }
        return true;
    }

    uint8_t result = PARAM_ACK_VALUE_UNSUPPORTED;
    if ((index >= 0) && (cam->settings.at(index).type == set.param_type)) {
        memcpy(cam->settings[index].value.data(), set.param_value, sizeof(set.param_value));
        result = PARAM_ACK_ACCEPTED;
    }
    const char* const value = (index >= 0) ? cam->settings.at(index).value.data() : set.param_value;
    mavlink_message_t ack{};
    (void) mavlink_msg_param_ext_ack_pack_chan(_mockLink->vehicleId(), targetCompId, _mockLink->outgoingMavlinkChannel(), &ack, set.param_id, value, set.param_type, result);
    _mockLink->respondWithMavlinkMessage(ack);
    qCDebug(MockLinkCameraLog) << "PARAM_EXT_SET" << paramId << "result" << result;
    return true;
}

void MockLinkCamera::_sendParamExtValue(uint8_t compId, const CameraSetting& setting, uint16_t count, uint16_t index)
{
    char paramId[MAVLINK_MSG_PARAM_EXT_VALUE_FIELD_PARAM_ID_LEN] = {};
    memcpy(paramId, setting.id.constData(), static_cast<size_t>(qMin(setting.id.size(), static_cast<qsizetype>(sizeof(paramId)))));
    mavlink_message_t msg{};
    (void) mavlink_msg_param_ext_value_pack_chan(
        _mockLink->vehicleId(), compId, _mockLink->outgoingMavlinkChannel(), &msg, paramId, setting.value.data(), setting.type, count, index);
    _mockLink->respondWithMavlinkMessage(msg);
}

bool MockLinkCamera::streamTransmitted(uint8_t compId, uint8_t streamId)
{
    QGCMutexLocker locker(_camerasMutex);
    const CameraState* cam = _findCamera(compId);
    return cam && (streamId >= 1) && (streamId <= cam->streamCount) && (cam->transmittedStreams & (1u << (streamId - 1)));
}

bool MockLinkCamera::_handleCameraCommand(const mavlink_command_long_t& request, uint8_t targetCompId)
{
    // Thread-safe access: Main thread modifying camera state that worker thread reads every 100ms.
    // Serialize all camera state modifications to avoid worker seeing inconsistent state
    // (e.g., trying to complete capture while main thread is starting a new one).
    QGCMutexLocker locker(_camerasMutex);
    CameraState* cam = _findCamera(targetCompId);
    if (!cam) {
        return false;
    }

    switch (request.command) {
    case MAV_CMD_REQUEST_CAMERA_INFORMATION:
        _sendCameraInformation(targetCompId);
        _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        return true;

    case MAV_CMD_REQUEST_CAMERA_SETTINGS:
        _sendCameraSettings(targetCompId);
        _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        return true;

    case MAV_CMD_REQUEST_STORAGE_INFORMATION:
        _sendStorageInformation(targetCompId);
        _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        return true;

    case MAV_CMD_REQUEST_CAMERA_CAPTURE_STATUS:
        _sendCameraCaptureStatus(targetCompId);
        _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        return true;

    case MAV_CMD_REQUEST_VIDEO_STREAM_INFORMATION:
        if (cam->capFlags & CAMERA_CAP_FLAGS_HAS_VIDEO_STREAM) {
            const uint8_t streamId = static_cast<uint8_t>(request.param1);
            if (streamId == 0) {
                // Request all streams
                for (uint8_t s = 1; s <= cam->streamCount; s++) {
                    _sendVideoStreamInformation(targetCompId, s);
                }
            } else {
                _sendVideoStreamInformation(targetCompId, streamId);
            }
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        } else {
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
        }
        return true;

    case MAV_CMD_REQUEST_VIDEO_STREAM_STATUS:
        if (cam->capFlags & CAMERA_CAP_FLAGS_HAS_VIDEO_STREAM) {
            const uint8_t streamId = static_cast<uint8_t>(request.param1);
            if (streamId == 0) {
                for (uint8_t s = 1; s <= cam->streamCount; s++) {
                    _sendVideoStreamStatus(targetCompId, s);
                }
            } else {
                _sendVideoStreamStatus(targetCompId, streamId);
            }
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        } else {
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
        }
        return true;

    case MAV_CMD_VIDEO_START_STREAMING:
    case MAV_CMD_VIDEO_STOP_STREAMING: {
        const int streamId = static_cast<int>(request.param1);
        if (!(cam->capFlags & CAMERA_CAP_FLAGS_HAS_VIDEO_STREAM) || (streamId < 0) || (streamId > cam->streamCount)) {
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
            return true;
        }
        // Stream 0 names every stream
        const uint32_t streams = (streamId == 0) ? ((1u << cam->streamCount) - 1) : (1u << (streamId - 1));
        if (request.command == MAV_CMD_VIDEO_START_STREAMING) {
            cam->transmittedStreams |= streams;
        } else {
            cam->transmittedStreams &= ~streams;
        }
        qCDebug(MockLinkCameraLog) << "Camera" << targetCompId << "transmits streams" << Qt::bin << cam->transmittedStreams;
        _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        return true;
    }

    case MAV_CMD_SET_CAMERA_MODE:
        if (cam->capFlags & CAMERA_CAP_FLAGS_HAS_MODES) {
            const uint8_t requestedMode = static_cast<uint8_t>(request.param2);

            if ((requestedMode != CAMERA_MODE_IMAGE) && (requestedMode != CAMERA_MODE_VIDEO)) {
                _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
                return true;
            }

            const bool supportsImageMode = (cam->capFlags & CAMERA_CAP_FLAGS_CAPTURE_IMAGE) || (cam->capFlags & CAMERA_CAP_FLAGS_HAS_VIDEO_STREAM);
            const bool supportsVideoMode = (cam->capFlags & CAMERA_CAP_FLAGS_CAPTURE_VIDEO) || (cam->capFlags & CAMERA_CAP_FLAGS_HAS_VIDEO_STREAM);

            if ((requestedMode == CAMERA_MODE_IMAGE && !supportsImageMode) || (requestedMode == CAMERA_MODE_VIDEO && !supportsVideoMode)) {
                _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
                return true;
            }

            cam->cameraMode = requestedMode;
            qCDebug(MockLinkCameraLog) << "Camera" << targetCompId << "mode set to" << cam->cameraMode;
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
            // Send updated settings after mode change
            _sendCameraSettings(targetCompId);
        } else {
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
        }
        return true;

    case MAV_CMD_IMAGE_START_CAPTURE:
        if (cam->capFlags & CAMERA_CAP_FLAGS_CAPTURE_IMAGE) {
            // clang-format off
            if ((cam->capFlags & CAMERA_CAP_FLAGS_HAS_MODES) &&
                (cam->cameraMode == CAMERA_MODE_VIDEO) &&
                !(cam->capFlags & CAMERA_CAP_FLAGS_CAN_CAPTURE_IMAGE_IN_VIDEO_MODE)) {
                // clang-format on
                _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
                return true;
            }

            const float interval = request.param2;
            const int count = static_cast<int>(request.param3);

            if (interval > 0) {
                // First interval image is captured on the next 10Hz tick
                cam->image_status = ImageCaptureInterval;
                cam->image_interval = interval;
                cam->intervalRemaining = count;
                cam->intervalLastCaptureMs = 0;
                cam->singleShotStartMs = 0;
            } else {
                // Single shot - start capture, count will increment after 0.5s
                cam->image_status = ImageCaptureInProgress;
                cam->image_interval = 0.0f;
                cam->singleShotStartMs = QDateTime::currentMSecsSinceEpoch();
            }

            qCDebug(MockLinkCameraLog) << "Camera" << targetCompId << "image capture started"
                                       << "interval:" << interval << "count:" << count;
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        } else {
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
        }
        return true;

    case MAV_CMD_IMAGE_STOP_CAPTURE:
        if (cam->capFlags & CAMERA_CAP_FLAGS_CAPTURE_IMAGE) {
            cam->image_status = ImageCaptureIdle;
            cam->image_interval = 0.0f;
            cam->intervalRemaining = 0;
            cam->singleShotStartMs = 0;
            qCDebug(MockLinkCameraLog) << "Camera" << targetCompId << "image capture stopped";
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        } else {
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
        }
        return true;

    case MAV_CMD_VIDEO_START_CAPTURE:
        if (cam->capFlags & CAMERA_CAP_FLAGS_CAPTURE_VIDEO) {
            // clang-format off
            if ((cam->capFlags & CAMERA_CAP_FLAGS_HAS_MODES) &&
                (cam->cameraMode == CAMERA_MODE_IMAGE) &&
                !(cam->capFlags & CAMERA_CAP_FLAGS_CAN_CAPTURE_VIDEO_IN_IMAGE_MODE)) {
                // clang-format on
                _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
                return true;
            }

            cam->recording = true;
            qCDebug(MockLinkCameraLog) << "Camera" << targetCompId << "video recording started";
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        } else {
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
        }
        return true;

    case MAV_CMD_VIDEO_STOP_CAPTURE:
        if (cam->capFlags & CAMERA_CAP_FLAGS_CAPTURE_VIDEO) {
            cam->recording = false;
            qCDebug(MockLinkCameraLog) << "Camera" << targetCompId << "video recording stopped";
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        } else {
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
        }
        return true;

    case MAV_CMD_STORAGE_FORMAT:
        qCDebug(MockLinkCameraLog) << "Camera" << targetCompId << "storage formatted";
        cam->imagesCaptured = 0;
        cam->image_status = ImageCaptureIdle;
        cam->image_interval = 0.0f;
        cam->intervalRemaining = 0;
        cam->singleShotStartMs = 0;
        _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        _sendStorageInformation(targetCompId);
        return true;

    case MAV_CMD_SET_CAMERA_ZOOM:
        if (cam->capFlags & CAMERA_CAP_FLAGS_HAS_BASIC_ZOOM) {
            // param2 is an absolute level for ZOOM_TYPE_RANGE and a direction for
            // ZOOM_TYPE_STEP and ZOOM_TYPE_CONTINUOUS (0 stops a continuous zoom).
            _advanceContinuousZoom(cam);
            switch (static_cast<int>(request.param1)) {
            case ZOOM_TYPE_RANGE:
                cam->zoomDirection = 0;
                cam->zoomLevel = request.param2;
                qCDebug(MockLinkCameraLog) << "Camera" << targetCompId << "zoom set to" << cam->zoomLevel;
                break;
            case ZOOM_TYPE_STEP:
                cam->zoomDirection = 0;
                cam->zoomLevel = std::clamp(cam->zoomLevel + (request.param2 * kZoomStepPercent), kZoomMinPercent, kZoomMaxPercent);
                qCDebug(MockLinkCameraLog) << "Camera" << targetCompId << "zoom stepped to" << cam->zoomLevel;
                break;
            case ZOOM_TYPE_CONTINUOUS:
                cam->zoomDirection = (request.param2 > 0) - (request.param2 < 0);
                cam->zoomAdvancedMs = _zoomNowMs();
                qCDebug(MockLinkCameraLog) << "Camera" << targetCompId << "continuous zoom direction" << cam->zoomDirection << "from" << cam->zoomLevel;
                break;
            default:
                break;
            }
            // Spec-minimal: CAMERA_SETTINGS is not broadcast after a zoom change.
            // The GCS must re-request it (MAVLink camera protocol v2).
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        } else {
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
        }
        return true;

    case MAV_CMD_SET_CAMERA_FOCUS:
        _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
        return true;

    case MAV_CMD_RESET_CAMERA_SETTINGS:
        cam->cameraMode = CAMERA_MODE_IMAGE;
        cam->zoomLevel = 1.0f;
        cam->zoomDirection = 0;
        cam->focusLevel = NAN;
        cam->image_status = ImageCaptureIdle;
        cam->image_interval = 0.0f;
        cam->intervalRemaining = 0;
        cam->singleShotStartMs = 0;
        qCDebug(MockLinkCameraLog) << "Camera" << targetCompId << "settings reset";
        _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        _sendCameraSettings(targetCompId);
        return true;

    case MAV_CMD_CAMERA_TRACK_POINT:
        if (cam->capFlags & CAMERA_CAP_FLAGS_HAS_TRACKING_POINT) {
            cam->trackingMode = CAMERA_TRACKING_MODE_POINT;
            cam->trackPointX = request.param1;
            cam->trackPointY = request.param2;
            cam->trackRadius = request.param3;
            // The rectangle fields are unknown while a point is tracked
            cam->trackRecTopX = NAN;
            cam->trackRecTopY = NAN;
            cam->trackRecBottomX = NAN;
            cam->trackRecBottomY = NAN;
            cam->trackAnchorX = request.param1;
            cam->trackAnchorY = request.param2;
            cam->trackingStartMs = QDateTime::currentMSecsSinceEpoch();
            qCDebug(MockLinkCameraLog) << "Camera" << targetCompId << "tracking point" << cam->trackPointX << cam->trackPointY << "radius" << cam->trackRadius;
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        } else {
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
        }
        return true;

    case MAV_CMD_CAMERA_TRACK_RECTANGLE:
        if (cam->capFlags & CAMERA_CAP_FLAGS_HAS_TRACKING_RECTANGLE) {
            cam->trackingMode = CAMERA_TRACKING_MODE_RECTANGLE;
            cam->trackRecTopX = request.param1;
            cam->trackRecTopY = request.param2;
            cam->trackRecBottomX = request.param3;
            cam->trackRecBottomY = request.param4;
            // The point fields are unknown while a rectangle is tracked
            cam->trackPointX = NAN;
            cam->trackPointY = NAN;
            cam->trackRadius = NAN;
            cam->trackAnchorX = (request.param1 + request.param3) / 2.0f;
            cam->trackAnchorY = (request.param2 + request.param4) / 2.0f;
            cam->trackingStartMs = QDateTime::currentMSecsSinceEpoch();
            qCDebug(MockLinkCameraLog) << "Camera" << targetCompId << "tracking rectangle" << cam->trackRecTopX << cam->trackRecTopY << "->" << cam->trackRecBottomX
                                       << cam->trackRecBottomY;
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        } else {
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_DENIED);
        }
        return true;

    case MAV_CMD_CAMERA_STOP_TRACKING:
        cam->trackingMode = CAMERA_TRACKING_MODE_NONE;
        cam->trackingStatusIntervalUs = -1;
        cam->trackingStatusLastSentMs = 0;
        qCDebug(MockLinkCameraLog) << "Camera" << targetCompId << "tracking stopped";
        _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
        return true;

    case MAV_CMD_SET_MESSAGE_INTERVAL: {
        const int msgId = static_cast<int>(request.param1);
        if (msgId == MAVLINK_MSG_ID_CAMERA_TRACKING_IMAGE_STATUS) {
            cam->trackingStatusIntervalUs = static_cast<qint64>(request.param2);
            cam->trackingStatusLastSentMs = 0;
            qCDebug(MockLinkCameraLog) << "Camera" << targetCompId << "tracking status interval" << cam->trackingStatusIntervalUs << "us";
            _sendCommandAck(targetCompId, request.command, MAV_RESULT_ACCEPTED);
            return true;
        }
        _sendCommandAck(targetCompId, request.command, MAV_RESULT_UNSUPPORTED);
        return true;
    }

    default:
        break;
    }

    return false;
}

bool MockLinkCamera::_handleRequestMessage(const mavlink_command_long_t& request, uint8_t targetCompId)
{
    QGCMutexLocker locker(_camerasMutex);
    const CameraState* cam = _findCamera(targetCompId);
    if (!cam) {
        return false;
    }

    const int msgId = static_cast<int>(request.param1);

    switch (msgId) {
    case MAVLINK_MSG_ID_CAMERA_INFORMATION:
        _sendCameraInformation(targetCompId);
        _sendCommandAck(targetCompId, MAV_CMD_REQUEST_MESSAGE, MAV_RESULT_ACCEPTED, msgId);
        return true;

    case MAVLINK_MSG_ID_CAMERA_SETTINGS:
        _sendCameraSettings(targetCompId);
        _sendCommandAck(targetCompId, MAV_CMD_REQUEST_MESSAGE, MAV_RESULT_ACCEPTED, msgId);
        return true;

    case MAVLINK_MSG_ID_STORAGE_INFORMATION:
        _sendStorageInformation(targetCompId);
        _sendCommandAck(targetCompId, MAV_CMD_REQUEST_MESSAGE, MAV_RESULT_ACCEPTED, msgId);
        return true;

    case MAVLINK_MSG_ID_CAMERA_CAPTURE_STATUS:
        _sendCameraCaptureStatus(targetCompId);
        _sendCommandAck(targetCompId, MAV_CMD_REQUEST_MESSAGE, MAV_RESULT_ACCEPTED, msgId);
        return true;

    case MAVLINK_MSG_ID_VIDEO_STREAM_INFORMATION: {
        if (!(cam->capFlags & CAMERA_CAP_FLAGS_HAS_VIDEO_STREAM)) {
            _sendCommandAck(targetCompId, MAV_CMD_REQUEST_MESSAGE, MAV_RESULT_DENIED, msgId);
            return true;
        }
        const uint8_t streamId = static_cast<uint8_t>(request.param2);
        if (streamId == 0) {
            for (uint8_t s = 1; s <= cam->streamCount; s++) {
                _sendVideoStreamInformation(targetCompId, s);
            }
        } else {
            _sendVideoStreamInformation(targetCompId, streamId);
        }
        _sendCommandAck(targetCompId, MAV_CMD_REQUEST_MESSAGE, MAV_RESULT_ACCEPTED, msgId);
        return true;
    }

    case MAVLINK_MSG_ID_VIDEO_STREAM_STATUS: {
        if (!(cam->capFlags & CAMERA_CAP_FLAGS_HAS_VIDEO_STREAM)) {
            _sendCommandAck(targetCompId, MAV_CMD_REQUEST_MESSAGE, MAV_RESULT_DENIED, msgId);
            return true;
        }
        const uint8_t streamId = static_cast<uint8_t>(request.param2);
        if (streamId == 0) {
            for (uint8_t s = 1; s <= cam->streamCount; s++) {
                _sendVideoStreamStatus(targetCompId, s);
            }
        } else {
            _sendVideoStreamStatus(targetCompId, streamId);
        }
        _sendCommandAck(targetCompId, MAV_CMD_REQUEST_MESSAGE, MAV_RESULT_ACCEPTED, msgId);
        return true;
    }

    default:
        // All commands addressed to a component must be acked, even unsupported ones.
        // Without this the requester's command queue keeps the request pending, blocking
        // further REQUEST_MESSAGE commands to this component.
        _sendCommandAck(targetCompId, MAV_CMD_REQUEST_MESSAGE, MAV_RESULT_DENIED, msgId);
        return true;
    }
}

void MockLinkCamera::_sendCameraInformation(uint8_t compId)
{
    const CameraState* cam = _findCamera(compId);
    if (!cam) {
        return;
    }

    const int cameraIndex = compId - MAV_COMP_ID_CAMERA;

    const uint8_t vendorName[32] = "MockLink";
    char cameraDefinitionUri[MAVLINK_MSG_CAMERA_INFORMATION_FIELD_CAM_DEFINITION_URI_LEN] = {};
    const uint16_t definitionVersion = cam->settings.isEmpty() ? 0 : 1;
    if (!cam->settings.isEmpty()) {
        // Served by the autopilot's MockLinkFTP
        (void) std::snprintf(cameraDefinitionUri, sizeof(cameraDefinitionUri), "mftp://[;comp=%d]%s", MAV_COMP_ID_AUTOPILOT1, kDefinitionPath);
    }
    const QString model = QStringLiteral("MockCam %1").arg(cameraIndex + 1);
    QByteArray modelBA = model.toLocal8Bit();
    modelBA.resize(MAVLINK_MSG_CAMERA_INFORMATION_FIELD_MODEL_NAME_LEN);

    mavlink_message_t msg{};
    (void) mavlink_msg_camera_information_pack_chan(
        _mockLink->vehicleId(), compId, _mockLink->outgoingMavlinkChannel(), &msg,
        0,                    // time_boot_ms
        vendorName, reinterpret_cast<const uint8_t*>(modelBA.constData()),
        0,                    // firmware_version
        NAN,                  // focal_length (unknown)
        NAN,                  // sensor_size_h (unknown)
        NAN,                  // sensor_size_v (unknown)
        1920,                 // resolution_h
        1080,                 // resolution_v
        0,                    // lens_id
        cam->capFlags,        // flags
        definitionVersion,    // cam_definition_version
        cameraDefinitionUri,  // cam_definition_uri
        cam->gimbalDeviceId,  // gimbal_device_id
        0);                   // flags (reserved)
    _mockLink->respondWithMavlinkMessage(msg);

    qCDebug(MockLinkCameraLog) << "Sent CAMERA_INFORMATION for compId:" << compId << "model:" << model;
}

void MockLinkCamera::setZoomClock(RuntimeScheduler& clock)
{
    QGCMutexLocker locker(_camerasMutex);
    _zoomClock = &clock;
}

qint64 MockLinkCamera::_zoomNowMs() const
{
    return _zoomClock ? _zoomClock->nowMs() : MonotonicClock::nowMs();
}

void MockLinkCamera::_advanceContinuousZoom(CameraState* cam)
{
    if (cam->zoomDirection == 0) {
        return;
    }
    const qint64 now = _zoomNowMs();
    const float elapsedSeconds = static_cast<float>(now - cam->zoomAdvancedMs) / 1000.0f;
    cam->zoomLevel = std::clamp(cam->zoomLevel + (cam->zoomDirection * kZoomContinuousPercentPerSecond * elapsedSeconds), kZoomMinPercent, kZoomMaxPercent);
    cam->zoomAdvancedMs = now;
}

void MockLinkCamera::_sendCameraSettings(uint8_t compId)
{
    CameraState* const cam = _findCamera(compId);
    if (!cam) {
        return;
    }
    _advanceContinuousZoom(cam);

    mavlink_message_t msg{};
    (void) mavlink_msg_camera_settings_pack_chan(
        _mockLink->vehicleId(), compId, _mockLink->outgoingMavlinkChannel(), &msg,
        0,                // time_boot_ms
        cam->cameraMode,  // mode_id
        cam->zoomLevel,   // zoomLevel
        cam->focusLevel,  // focusLevel
        0);               // camera_device_id
    _mockLink->respondWithMavlinkMessage(msg);

    qCDebug(MockLinkCameraLog) << "Sent CAMERA_SETTINGS for compId:" << compId << "mode:" << cam->cameraMode << "zoom:" << cam->zoomLevel << "focus:" << cam->focusLevel;
}

void MockLinkCamera::_sendStorageInformation(uint8_t compId)
{
    const char storageName[MAVLINK_MSG_STORAGE_INFORMATION_FIELD_NAME_LEN] = {};

    mavlink_message_t msg{};
    (void) mavlink_msg_storage_information_pack_chan(
        _mockLink->vehicleId(), compId, _mockLink->outgoingMavlinkChannel(), &msg,
        0,                                                       // time_boot_ms
        1,                                                       // storage_id
        1,                                                       // storage_count
        STORAGE_STATUS_READY,                                    // status
        static_cast<float>(kStorageTotalMiB),                    // total_capacity (MiB)
        static_cast<float>(kStorageTotalMiB - kStorageFreeMiB),  // used_capacity (MiB)
        static_cast<float>(kStorageFreeMiB),                     // available_capacity (MiB)
        NAN,                                                     // read_speed
        NAN,                                                     // write_speed
        STORAGE_TYPE_SD,                                         // type
        storageName,                                             // name
        0);                                                      // storage_usage
    _mockLink->respondWithMavlinkMessage(msg);

    qCDebug(MockLinkCameraLog) << "Sent STORAGE_INFORMATION for compId:" << compId;
}

void MockLinkCamera::_sendCameraCaptureStatus(uint8_t compId)
{
    const CameraState* cam = _findCamera(compId);
    if (!cam) {
        return;
    }

    mavlink_message_t msg{};
    (void) mavlink_msg_camera_capture_status_pack_chan(
        _mockLink->vehicleId(), compId, _mockLink->outgoingMavlinkChannel(), &msg,
        0,                                    // time_boot_ms
        cam->image_status,                    // image_status (ImageCaptureStatus enum)
        cam->recording ? 1 : 0,               // video_status (0=idle, 1=running)
        cam->image_interval,                  // image_interval
        0,                                    // recording_time_ms
        static_cast<float>(kStorageFreeMiB),  // available_capacity
        cam->imagesCaptured,                  // image_count
        0);                                   // camera_device_id
    _mockLink->respondWithMavlinkMessage(msg);

    qCDebug(MockLinkCameraLog) << "Sent CAMERA_CAPTURE_STATUS for compId:" << compId << "status:" << _imageCaptureStatusToString(cam->image_status)
                               << "interval:" << cam->image_interval << "recording:" << cam->recording << "images:" << cam->imagesCaptured;
}

void MockLinkCamera::_sendCameraImageCaptured(uint8_t compId)
{
    const CameraState* cam = _findCamera(compId);
    if (!cam) {
        return;
    }

    // Use vehicle's current position for image location
    // In a real camera this would be the position when the image was taken
    const int32_t lat = static_cast<int32_t>(_mockLink->vehicleLatitude() * 1e7);
    const int32_t lon = static_cast<int32_t>(_mockLink->vehicleLongitude() * 1e7);
    const float alt = static_cast<float>(_mockLink->vehicleAltitudeAMSL());
    const float q[4] = {1.0f, 0.0f, 0.0f, 0.0f};  // quaternion (not used in this mock, set to identity)
    const char fileUrl[MAVLINK_MSG_CAMERA_IMAGE_CAPTURED_FIELD_FILE_URL_LEN] = {};

    mavlink_message_t msg{};
    (void) mavlink_msg_camera_image_captured_pack_chan(
        _mockLink->vehicleId(), compId, _mockLink->outgoingMavlinkChannel(), &msg,
        0,                                  // time_boot_ms
        0,                                  // time_utc
        (compId - MAV_COMP_ID_CAMERA) + 1,  // camera_id (1-based, derived from compId)
        lat,                                // lat (degrees * 1E7)
        lon,                                // lon (degrees * 1E7)
        alt,                                // alt (MSL)
        alt,                                // relative_alt (same as MSL for simplicity)
        q,                                  // q (quaternion, unused)
        cam->imagesCaptured,                // image_index
        1,                                  // capture_result (1=success)
        fileUrl);                           // file_url
    _mockLink->respondWithMavlinkMessage(msg);

    qCDebug(MockLinkCameraLog) << "Sent CAMERA_IMAGE_CAPTURED for compId:" << compId << "index:" << cam->imagesCaptured;
}

uint16_t MockLinkCamera::_thermalStreamFlags() const
{
    // mavlink-camera-manager flags a stream as thermal or as running, never as both
    return (_thermalStream == MockConfiguration::CameraThermalStreamSecondCamera)
        ? VIDEO_STREAM_STATUS_FLAGS_THERMAL
        : (VIDEO_STREAM_STATUS_FLAGS_THERMAL | VIDEO_STREAM_STATUS_FLAGS_RUNNING);
}

void MockLinkCamera::_sendVideoStreamInformation(uint8_t compId, uint8_t streamId)
{
    const CameraState* cam = _findCamera(compId);
    if (!cam || (streamId < 1) || (streamId > cam->streamCount)) {
        return;
    }
    const bool thermal = (streamId == cam->thermalStreamId);

    const int cameraIndex = compId - MAV_COMP_ID_CAMERA;
    const QString name = (thermal ? QStringLiteral("Thermal %1-%2") : QStringLiteral("Stream %1-%2")).arg(cameraIndex + 1).arg(streamId);
    QByteArray nameBA = name.toLocal8Bit();
    nameBA.resize(MAVLINK_MSG_VIDEO_STREAM_INFORMATION_FIELD_NAME_LEN);

    // Match the transport/codec/URI to whatever MockLink is actually serving so QGC's
    // receiver auto-configures correctly. Falls back to a static UDP H.264 advertisement
    // when no live stream is being served (e.g. GStreamer streaming disabled at build).
    uint8_t streamType = VIDEO_STREAM_TYPE_RTPUDP;
    uint8_t encoding = VIDEO_STREAM_ENCODING_H264;
    QString uri = QStringLiteral("udp://127.0.0.1:5600");
    uint16_t flags = VIDEO_STREAM_STATUS_FLAGS_RUNNING;

    MockConfiguration::VideoStreamType servedType = MockConfiguration::VideoStreamNone;
    QString servedUri;
    _mockLink->servedVideoStream(servedType, servedUri);
    switch (servedType) {
    case MockConfiguration::VideoStreamRtpUdpH264:
        streamType = VIDEO_STREAM_TYPE_RTPUDP;
        encoding = VIDEO_STREAM_ENCODING_H264;
        uri = servedUri;
        break;
    case MockConfiguration::VideoStreamRtpUdpH265:
        streamType = VIDEO_STREAM_TYPE_RTPUDP;
        encoding = VIDEO_STREAM_ENCODING_H265;
        uri = servedUri;
        break;
    case MockConfiguration::VideoStreamRtspH264:
        streamType = VIDEO_STREAM_TYPE_RTSP;
        encoding = VIDEO_STREAM_ENCODING_H264;
        uri = servedUri;
        break;
    case MockConfiguration::VideoStreamMpegTsUdp:
        streamType = VIDEO_STREAM_TYPE_MPEG_TS;
        encoding = VIDEO_STREAM_ENCODING_H264;
        uri = servedUri;
        break;
    case MockConfiguration::VideoStreamMpegTsTcp:
        streamType = VIDEO_STREAM_TYPE_TCP_MPEG;
        encoding = VIDEO_STREAM_ENCODING_H264;
        uri = servedUri;
        break;
    case MockConfiguration::VideoStreamNone:
        // A specific stream type was requested but no live server is running (start failed, or no GStreamer).
        // Advertise it as not-running with an empty URI so QGC doesn't try to open a receiver
        // on a dead stream (video auto-configuration keys off the URI, not the RUNNING flag).
        // When nothing was requested (the default), keep the historical static UDP advertisement.
        if (_mockLink->requestedVideoStreamType() != MockConfiguration::VideoStreamNone) {
            flags = 0;
            uri.clear();
        }
        break;
    }
    if (thermal) {
        // The stream server serves the visible-light stream only: the thermal one has an address of its own, a port
        // the server sends none of its stream types to.
        streamType = VIDEO_STREAM_TYPE_RTPUDP;
        encoding = VIDEO_STREAM_ENCODING_H264;
        uri = QStringLiteral("udp://127.0.0.1:5602");
        flags = _thermalStreamFlags();
    }

    // mavlink-camera-manager sends no count
    const uint8_t streamCount = (_thermalStream == MockConfiguration::CameraThermalStreamSecondCamera) ? 0 : cam->streamCount;

    QByteArray uriBA = uri.toLocal8Bit();
    uriBA.resize(MAVLINK_MSG_VIDEO_STREAM_INFORMATION_FIELD_URI_LEN);

    mavlink_message_t msg{};
    (void) mavlink_msg_video_stream_information_pack_chan(
        _mockLink->vehicleId(), compId, _mockLink->outgoingMavlinkChannel(), &msg,
        streamId,     // stream_id
        streamCount,  // count
        streamType,   // type
        flags,        // flags
        30,           // framerate
        1280,         // resolution_h (matches MockVideoStreamServer test source)
        720,          // resolution_v
        2'000'000,    // bitrate (bits/s, matches encoder settings)
        0,            // rotation
        70,           // hfov
        nameBA.constData(), uriBA.constData(), encoding,
        0,            // camera_device_id
        0);           // vfov (unknown)
    _mockLink->respondWithMavlinkMessage(msg);

    qCDebug(MockLinkCameraLog) << "Sent VIDEO_STREAM_INFORMATION for compId:" << compId << "stream:" << streamId << "type:" << streamType << "uri:" << uri;
}

void MockLinkCamera::_sendVideoStreamStatus(uint8_t compId, uint8_t streamId)
{
    // Mirror the served/requested logic in _sendVideoStreamInformation: when a specific
    // stream type was requested but no live server is running, report not-running so
    // STATUS doesn't overwrite the non-running state advertised in INFORMATION.
    uint16_t flags = VIDEO_STREAM_STATUS_FLAGS_RUNNING;
    MockConfiguration::VideoStreamType servedType = MockConfiguration::VideoStreamNone;
    QString servedUri;
    _mockLink->servedVideoStream(servedType, servedUri);
    if (servedType == MockConfiguration::VideoStreamNone && _mockLink->requestedVideoStreamType() != MockConfiguration::VideoStreamNone) {
        flags = 0;
    }
    // QGC takes a stream's flags from its status as well
    const CameraState* cam = _findCamera(compId);
    if (cam && (streamId == cam->thermalStreamId)) {
        flags = _thermalStreamFlags();
    }

    mavlink_message_t msg{};
    (void) mavlink_msg_video_stream_status_pack_chan(
        _mockLink->vehicleId(), compId, _mockLink->outgoingMavlinkChannel(), &msg,
        streamId,   // stream_id
        flags,      // flags
        30,         // framerate
        1280,       // resolution_h (matches MockVideoStreamServer test source)
        720,        // resolution_v
        2'000'000,  // bitrate (bits/s, matches encoder settings)
        0,          // rotation
        70,         // hfov
        0,          // camera_device_id
        0);         // vfov (unknown)
    _mockLink->respondWithMavlinkMessage(msg);

    qCDebug(MockLinkCameraLog) << "Sent VIDEO_STREAM_STATUS for compId:" << compId << "stream:" << streamId;
}

void MockLinkCamera::_sendCameraTrackingImageStatus(uint8_t compId)
{
    const CameraState* cam = _findCamera(compId);
    if (!cam || cam->trackingMode == CAMERA_TRACKING_MODE_NONE) {
        return;
    }

    mavlink_message_t msg{};
    (void) mavlink_msg_camera_tracking_image_status_pack_chan(
        _mockLink->vehicleId(), compId, _mockLink->outgoingMavlinkChannel(), &msg,
        CAMERA_TRACKING_STATUS_FLAGS_ACTIVE,   // tracking_status
        cam->trackingMode,                     // tracking_mode
        CAMERA_TRACKING_TARGET_DATA_EMBEDDED,  // target_data
        cam->trackPointX,                      // point_x
        cam->trackPointY,                      // point_y
        cam->trackRadius,                      // radius
        cam->trackRecTopX,                     // rec_top_x
        cam->trackRecTopY,                     // rec_top_y
        cam->trackRecBottomX,                  // rec_bottom_x
        cam->trackRecBottomY,                  // rec_bottom_y
        0);                                    // camera_device_id
    _mockLink->respondWithMavlinkMessage(msg);
}

void MockLinkCamera::_sendCommandAck(uint8_t compId, uint16_t command, uint8_t result, int requestedMsgId)
{
    mavlink_message_t msg{};
    (void) mavlink_msg_command_ack_pack_chan(
        _mockLink->vehicleId(), compId, _mockLink->outgoingMavlinkChannel(), &msg, command, result,
        0,   // progress
        0,   // result_param2
        0,   // target_system
        0);  // target_component
    _mockLink->respondWithMavlinkMessage(msg);

    QString commandName = MissionCommandTree::instance()->rawName(static_cast<MAV_CMD>(command));
    QString logMsg = QStringLiteral("Sent COMMAND_ACK for compId: %1 command: %2 result: %3").arg(compId).arg(commandName).arg(result);

    if (command == MAV_CMD_REQUEST_MESSAGE && requestedMsgId >= 0) {
        const mavlink_message_info_t* info = MAVLinkMessageInfo::byId(static_cast<uint32_t>(requestedMsgId));
        QString msgName = info ? info->name : QString::number(requestedMsgId);
        logMsg += QStringLiteral(" requestedMsg: %1").arg(msgName);
    }

    qCDebug(MockLinkCameraLog) << logMsg;
}
