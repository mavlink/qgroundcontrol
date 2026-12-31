#pragma once

#include <array>
#include <cmath>

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QPointer>

#include "MAVLinkLib.h"
#include "MockConfiguration.h"
#include "QGCMutex.h"

class MockLink;
class RuntimeScheduler;

/// \brief Simulates MAVLink Camera Protocol v2 components for MockLink.
///
/// Two cameras are provided:
///   Camera 1 (MAV_COMP_ID_CAMERA)  – full-featured: video capture, photo capture,
///       mode switching, basic zoom, video streaming
///       (udp://127.0.0.1:5600, H.264 RTP, 1920×1080 @ 30 fps),
///       and image capture while in video mode.
///   Camera 2 (MAV_COMP_ID_CAMERA2) – photo-only: image capture only; video,
///       mode switching, zoom, focus, and streaming commands are denied.
///
/// MockConfiguration::CameraThermalStream makes one of the streams a thermal one:
/// camera 1's second stream, or the only stream of camera 2, with camera 1 left
/// one stream as well. Either is advertised at udp://127.0.0.1:5602 (H.264 RTP),
/// where nothing is sent, and is transmitted only once it is asked for.
///
/// Supported MAVLink commands:
///   MAV_CMD_REQUEST_MESSAGE (CAMERA_INFORMATION, CAMERA_SETTINGS,
///       STORAGE_INFORMATION, CAMERA_CAPTURE_STATUS,
///       VIDEO_STREAM_INFORMATION, VIDEO_STREAM_STATUS)
///   MAV_CMD_REQUEST_CAMERA_INFORMATION / SETTINGS / STORAGE / CAPTURE_STATUS
///   MAV_CMD_REQUEST_VIDEO_STREAM_INFORMATION / STATUS
///   MAV_CMD_VIDEO_START_STREAMING / VIDEO_STOP_STREAMING
///   MAV_CMD_SET_CAMERA_MODE
///   MAV_CMD_IMAGE_START_CAPTURE / IMAGE_STOP_CAPTURE
///   MAV_CMD_VIDEO_START_CAPTURE / VIDEO_STOP_CAPTURE
///   MAV_CMD_STORAGE_FORMAT
///   MAV_CMD_SET_CAMERA_ZOOM / SET_CAMERA_FOCUS
///   MAV_CMD_RESET_CAMERA_SETTINGS
///   MAV_CMD_CAMERA_TRACK_POINT / TRACK_RECTANGLE / STOP_TRACKING
///
/// MockConfiguration::cameraHasDefinition gives camera 1 a camera definition file, which
/// MockLinkFTP serves at kDefinitionPath, and answers PARAM_EXT_REQUEST_LIST,
/// PARAM_EXT_REQUEST_READ and PARAM_EXT_SET for its exposure settings.
///
/// Simulated storage: 16 GiB total, 8 GiB free, SD card.
///
/// Spec-minimal (MAVLink camera protocol v2): CAMERA_CAPTURE_STATUS is only sent
/// on request, never pushed after a command ack; the GCS must poll for it.
/// CAMERA_IMAGE_CAPTURED is broadcast per captured image, as the protocol requires.
///
class MockLinkCamera
{
public:
    /// Image capture status values
    enum ImageCaptureStatus
    {
        // clang-format off
        ImageCaptureIdle            = 0,   ///< No capture in progress
        ImageCaptureInProgress      = 1,   ///< Single image capture in progress
        ImageCaptureInterval        = 2,   ///< Interval capture enabled
        ImageCaptureIntervalCapture = 3,   ///< Interval capture with capture in progress
        // clang-format on
    };

    /// Where MockLinkFTP serves the camera definition file of a camera that has one
    static constexpr const char* kDefinitionPath = "/camera.xml";

    /// A setting of the camera definition file, as PARAM_EXT messages carry it
    struct CameraSetting
    {
        QByteArray id;
        uint8_t type = MAV_PARAM_EXT_TYPE_UINT32;  ///< MAV_PARAM_EXT_TYPE enum
        std::array<char, MAVLINK_MSG_PARAM_EXT_SET_FIELD_PARAM_VALUE_LEN> value{};
    };

    /// Per-camera simulated state
    struct CameraState
    {
        uint8_t compId = MAV_COMP_ID_CAMERA;
        uint32_t capFlags = 0;                   ///< CAMERA_CAP_FLAGS
        uint8_t cameraMode = CAMERA_MODE_IMAGE;  ///< CAMERA_MODE enum
        bool recording = false;
        int imagesCaptured = 0;
        float zoomLevel = 1.0f;
        int zoomDirection = 0;                    ///< Continuous zoom: 1 tele, -1 wide, 0 stopped
        qint64 zoomAdvancedMs = 0;                ///< When continuous zoom last brought zoomLevel up to date
        float focusLevel = NAN;                   ///< NaN: focus is not supported, so its level is unknown
        uint8_t image_status = ImageCaptureIdle;  ///< ImageCaptureStatus enum
        float image_interval = 0.0f;              ///< Interval between image captures (seconds)
        qint64 singleShotStartMs = 0;             ///< Timestamp when single-shot capture started (0 = not active)
        int intervalRemaining = 0;                ///< Images left in interval capture (0 = unlimited)
        qint64 intervalLastCaptureMs = 0;         ///< Timestamp of last interval capture
        uint32_t transmittedStreams = 1;          ///< Bit (stream id - 1) per stream; stream 1 at boot
        uint8_t streamCount = kNumStreams;        ///< Streams advertised, with the ids 1 to streamCount
        uint8_t thermalStreamId = 0;              ///< The stream that is a thermal one (0 = none)
        uint8_t gimbalDeviceId = 0;               ///< The gimbal the camera is on (0 = none)
        QList<CameraSetting> settings;            ///< Empty: the camera has no camera definition file

        // Tracking state
        uint8_t trackingMode = CAMERA_TRACKING_MODE_NONE;  ///< CAMERA_TRACKING_MODE enum
        float trackPointX = 0.0f;
        float trackPointY = 0.0f;
        float trackRadius = 0.0f;
        float trackRecTopX = 0.0f;
        float trackRecTopY = 0.0f;
        float trackRecBottomX = 0.0f;
        float trackRecBottomY = 0.0f;
        qint64 trackingStatusIntervalUs = -1;  ///< Interval for CAMERA_TRACKING_IMAGE_STATUS (-1 = disabled)
        qint64 trackingStatusLastSentMs = 0;   ///< Timestamp of last tracking status message
        qint64 trackingStartMs = 0;            ///< Timestamp when tracking was started (for drift animation)
        float trackAnchorX = 0.0f;             ///< Original center X of tracked target
        float trackAnchorY = 0.0f;             ///< Original center Y of tracked target
    };

    explicit MockLinkCamera(MockLink* mockLink, bool captureVideo = true, bool captureImage = true, bool hasModes = true, bool hasVideoStream = true,
                            bool canCaptureImageInVideoMode = true, bool canCaptureVideoInImageMode = false, bool hasBasicZoom = true, bool hasTrackingPoint = false,
                            bool hasTrackingRectangle = false, MockConfiguration::CameraThermalStream thermalStream = MockConfiguration::CameraThermalStreamNone,
                            bool hasDefinition = false);
    ~MockLinkCamera() = default;

    /// Send heartbeats for all simulated camera components (call from 10Hz tasks)
    void sendCameraHeartbeats();

    /// Update camera states (call from 10Hz tasks)
    void run10HzTasks();

    /// Handle all incoming MAVLink messages for camera.
    /// @return true if the message was handled by the camera
    bool handleMavlinkMessage(const mavlink_message_t& msg);

    /// Whether camera @p compId transmits its stream @p streamId: its first stream until
    /// MAV_CMD_VIDEO_STOP_STREAMING, another one after MAV_CMD_VIDEO_START_STREAMING.
    bool streamTransmitted(uint8_t compId, uint8_t streamId);

    /// Puts camera @p compId on a gimbal, before the camera is asked for its information.
    void setZoomClock(RuntimeScheduler& clock);
    void setGimbalDeviceId(uint8_t compId, uint8_t gimbalDeviceId);

private:
    /// Handle a COMMAND_LONG that targets a camera component.
    /// @return true if the command was handled (ack already sent)
    bool _handleCameraCommand(const mavlink_command_long_t& request, uint8_t targetCompId);

    /// Handle a MAV_CMD_REQUEST_MESSAGE for camera-related message IDs.
    /// @return true if the message ID was handled
    bool _handleRequestMessage(const mavlink_command_long_t& request, uint8_t targetCompId);

    /// Handle PARAM_EXT_REQUEST_LIST, PARAM_EXT_REQUEST_READ and PARAM_EXT_SET for a camera's settings.
    /// @return true if the message targets a camera
    bool _handleParamExt(const mavlink_message_t& msg);
    void _sendParamExtValue(uint8_t compId, const CameraSetting& setting, uint16_t count, uint16_t index) QGC_REQUIRES(_camerasMutex);

    void _sendCameraInformation(uint8_t compId) QGC_REQUIRES(_camerasMutex);
    void _sendCameraSettings(uint8_t compId) QGC_REQUIRES(_camerasMutex);
    void _sendStorageInformation(uint8_t compId);
    void _sendCameraCaptureStatus(uint8_t compId) QGC_REQUIRES(_camerasMutex);
    void _sendCameraImageCaptured(uint8_t compId) QGC_REQUIRES(_camerasMutex);
    void _sendVideoStreamInformation(uint8_t compId, uint8_t streamId) QGC_REQUIRES(_camerasMutex);
    void _sendVideoStreamStatus(uint8_t compId, uint8_t streamId) QGC_REQUIRES(_camerasMutex);
    void _sendCameraTrackingImageStatus(uint8_t compId) QGC_REQUIRES(_camerasMutex);
    void _sendCommandAck(uint8_t compId, uint16_t command, uint8_t result, int requestedMsgId = -1);

    CameraState* _findCamera(uint8_t compId) QGC_REQUIRES(_camerasMutex);
    /// Moves @p cam's zoom level on by the continuous zoom since it was last brought up to date.
    qint64 _zoomNowMs() const QGC_REQUIRES(_camerasMutex);
    void _advanceContinuousZoom(CameraState* cam) QGC_REQUIRES(_camerasMutex);
    /// The VIDEO_STREAM_STATUS_FLAGS of the thermal stream.
    uint16_t _thermalStreamFlags() const;
    static const char* _imageCaptureStatusToString(uint8_t status);

    static constexpr uint8_t kNumCameras = 2;
    static constexpr uint8_t kNumStreams = 2;            ///< Streams per camera, unless each camera has one stream
    static constexpr uint32_t kStorageTotalMiB = 16384;  ///< 16 GiB simulated SD card
    static constexpr uint32_t kStorageFreeMiB = 8192;    ///< 8 GiB free
    static constexpr float kZoomMinPercent = 0.0f;       ///< CAMERA_SETTINGS.zoomLevel range
    static constexpr float kZoomMaxPercent = 100.0f;
    static constexpr float kZoomStepPercent = 10.0f;     ///< Zoom range change per ZOOM_TYPE_STEP
    static constexpr float kZoomContinuousPercentPerSecond = 20.0f;

    MockLink* _mockLink = nullptr;
    const MockConfiguration::CameraThermalStream _thermalStream;
    CameraState _cameras[kNumCameras] QGC_GUARDED_BY(_camerasMutex);  ///< Simulated cameras
    /// Protects _cameras array from race conditions between:
    ///   - Main thread: _handleCameraCommand() modifying camera state on MAVLink commands
    ///   - Worker thread: run10HzTasks() reading capture status and updating capture counts
    ///   Race example: Main sets singleShotStartMs while Worker checks it for completion
    QGCMutex _camerasMutex;
    QPointer<RuntimeScheduler> _zoomClock QGC_GUARDED_BY(_camerasMutex);
};
