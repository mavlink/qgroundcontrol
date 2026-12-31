#include "SimulatedCameraControl.h"

#include "AppMessages.h"
#include "CameraVideo.h"
#include "FlyViewSettings.h"
#include "QGCLoggingCategory.h"
#include "SettingsManager.h"
#include "Vehicle.h"

QGC_LOGGING_CATEGORY(SimulatedCameraControlLog, "Camera.SimulatedCameraControl")

SimulatedCameraControl::SimulatedCameraControl(Vehicle* vehicle, QObject* parent)
    : MavlinkCameraControlInterface(vehicle, parent)
{
    qCDebug(SimulatedCameraControlLog) << this;

    if (auto* const video = CameraVideo::instance()) {
        (void) connect(video, &CameraVideo::recordingChanged, this, &SimulatedCameraControl::videoCaptureStatusChanged);
        (void) connect(video, &CameraVideo::hasVideoChanged, this, &SimulatedCameraControl::infoChanged);
        (void) connect(video, &CameraVideo::decodingChanged, this, &SimulatedCameraControl::infoChanged);
        (void) connect(video, &CameraVideo::hasVideoChanged, this, &SimulatedCameraControl::captureVideoStateChanged);
        (void) connect(video, &CameraVideo::decodingChanged, this, &SimulatedCameraControl::captureVideoStateChanged);
    }
    (void) connect(this, &SimulatedCameraControl::videoCaptureStatusChanged, this, &SimulatedCameraControl::captureVideoStateChanged);
    (void) connect(this, &SimulatedCameraControl::photoCaptureStatusChanged, this, &SimulatedCameraControl::captureVideoStateChanged);
    (void) connect(this, &SimulatedCameraControl::cameraModeChanged, this, &SimulatedCameraControl::captureVideoStateChanged);
    (void) connect(this, &SimulatedCameraControl::photoCaptureStatusChanged, this, &SimulatedCameraControl::capturePhotosStateChanged);
    (void) connect(this, &SimulatedCameraControl::cameraModeChanged, this, &SimulatedCameraControl::capturePhotosStateChanged);

    (void) connect(SettingsManager::instance()->flyViewSettings()->showSimpleCameraControl(), &Fact::rawValueChanged, this, &SimulatedCameraControl::infoChanged);

    if (canRecordVideo()) {
        _cameraMode = CAM_MODE_VIDEO;
    } else if (canTakePhoto()) {
        _cameraMode = CAM_MODE_PHOTO;
    } else {
        _cameraMode = CAM_MODE_UNDEFINED;
    }

    _videoRecordTimeUpdateTimer.setInterval(1000);
    (void) connect(&_videoRecordTimeUpdateTimer, &QTimer::timeout, this, &SimulatedCameraControl::recordTimeChanged);
}

SimulatedCameraControl::~SimulatedCameraControl()
{
    qCDebug(SimulatedCameraControlLog) << this;
}

QString SimulatedCameraControl::recordTimeStr() const
{
    return recordTimeToString(recordTime());
}

void SimulatedCameraControl::setCameraMode(CameraMode cameraMode)
{
    qCDebug(SimulatedCameraControlLog) << cameraModeToStr(cameraMode);

    if (!hasModes()) {
        qCWarning(SimulatedCameraControlLog) << "Set camera mode denied - camera does not support modes";
        return;
    }

    switch (cameraMode) {
    case CAM_MODE_VIDEO:
        _setCameraMode(CAM_MODE_VIDEO);
        break;
    case CAM_MODE_PHOTO:
        _setCameraMode(CAM_MODE_PHOTO);
        break;
    default:
        qCWarning(SimulatedCameraControlLog) << "Invalid mode" << cameraMode;
        break;
    }
}

void SimulatedCameraControl::_setCameraMode(CameraMode mode)
{
    if (_cameraMode != mode) {
        _cameraMode = mode;
        emit cameraModeChanged();
    }
}

void SimulatedCameraControl::toggleCameraMode()
{
    if (!hasModes()) {
        qCWarning(SimulatedCameraControlLog) << "Toggle camera mode denied - camera does not support modes";
        return;
    }
    if ((_cameraMode == CAM_MODE_PHOTO) || (_cameraMode == CAM_MODE_SURVEY)) {
        setCameraModeVideo();
    } else if (_cameraMode == CAM_MODE_VIDEO) {
        setCameraModePhoto();
    }
}

bool SimulatedCameraControl::toggleVideoRecording()
{
    const auto* const video = CameraVideo::instance();
    return video && (video->recording() ? stopVideoRecording() : startVideoRecording());
}

void SimulatedCameraControl::setCameraModeVideo()
{
    if (!hasModes()) {
        qCWarning(SimulatedCameraControlLog) << "Camera does not support modes";
        return;
    }

    _setCameraMode(CAM_MODE_VIDEO);
}

void SimulatedCameraControl::setCameraModePhoto()
{
    if (!hasModes()) {
        qCWarning(SimulatedCameraControlLog) << "Camera does not support modes";
        return;
    }

    _setCameraMode(CAM_MODE_PHOTO);
}

bool SimulatedCameraControl::takePhoto()
{
    if (!canTakePhoto()) {
        qCWarning(SimulatedCameraControlLog) << "Camera does not handle image capture";
        return false;
    }

    if (_photoCaptureStatus() != PHOTO_CAPTURE_IDLE) {
        qCWarning(SimulatedCameraControlLog) << "Camera not idle";
        return false;
    }

    if ((_cameraMode != CAM_MODE_PHOTO) && (_cameraMode != CAM_MODE_SURVEY)) {
        qCWarning(SimulatedCameraControlLog) << "Camera not in correct mode:" << cameraModeToStr(_cameraMode);
        return false;
    }

    switch (photoCaptureMode()) {
    case PHOTO_CAPTURE_SINGLE:
        _vehicle->triggerSimpleCamera();
        _photoCaptureStatusValue = PHOTO_CAPTURE_IN_PROGRESS;
        emit photoCaptureStatusChanged();
        QTimer::singleShot(500, this, [this]() {
            _photoCaptureStatusValue = PHOTO_CAPTURE_IDLE;
            emit photoCaptureStatusChanged();
        });
        return true;
    case PHOTO_CAPTURE_TIMELAPSE:
        QGC::showAppMessage(tr("Time lapse capture not supported by this camera"));
    default:
        break;
    }

    return false;
}

bool SimulatedCameraControl::startVideoRecording()
{
    auto* const video = CameraVideo::instance();
    if (!video || !video->hasVideo()) {
        qCWarning(SimulatedCameraControlLog) << "Camera does not handle video capture";
        return false;
    }
    if (_cameraMode == CAM_MODE_PHOTO) {
        qCWarning(SimulatedCameraControlLog) << "Camera does not take video in photo mode";
        return false;
    }
    if (video->recording()) {
        qCWarning(SimulatedCameraControlLog) << "Camera already recording";
        return false;
    }

    _videoRecordTimeUpdateTimer.start();
    _videoRecordTimeElapsedTimer.start();
    video->startRecording();
    return true;
}

bool SimulatedCameraControl::stopVideoRecording()
{
    auto* const video = CameraVideo::instance();
    if (!video || !video->recording()) {
        qCWarning(SimulatedCameraControlLog) << "Camera not recording";
        return false;
    }

    _videoRecordTimeUpdateTimer.stop();
    video->stopRecording();
    return true;
}

quint32 SimulatedCameraControl::recordTime() const
{
    return (_videoRecordTimeUpdateTimer.isActive() ? _videoRecordTimeElapsedTimer.elapsed() : 0);
}

bool SimulatedCameraControl::canRecordVideo() const
{
    const auto* const video = CameraVideo::instance();
    return video && video->hasVideo();
}

bool SimulatedCameraControl::canTakePhoto() const
{
    return SettingsManager::instance()->flyViewSettings()->showSimpleCameraControl()->rawValue().toBool();
}

bool SimulatedCameraControl::hasModes() const
{
    return (canTakePhoto() && canRecordVideo());
}

bool SimulatedCameraControl::hasVideoStream() const
{
    const auto* const video = CameraVideo::instance();
    return video && video->decoding();
}

MavlinkCameraControlInterface::CaptureVideoState SimulatedCameraControl::captureVideoState() const
{
    const auto* const video = CameraVideo::instance();
    if (!video || !video->hasVideo()) {
        return CaptureVideoStateDisabled;
    }
    if (video->recording()) {
        return CaptureVideoStateCapturing;
    }
    if (_photoCaptureStatus() != PHOTO_CAPTURE_IDLE) {
        return CaptureVideoStateDisabled;
    }
    return CaptureVideoStateIdle;
}

MavlinkCameraControlInterface::CapturePhotosState SimulatedCameraControl::capturePhotosState() const
{
    if (_photoCaptureStatus() == PHOTO_CAPTURE_IN_PROGRESS) {
        return CapturePhotosStateCapturingSinglePhoto;
    }
    if (_photoCaptureStatus() == PHOTO_CAPTURE_INTERVAL_IN_PROGRESS || _photoCaptureStatus() == PHOTO_CAPTURE_INTERVAL_IDLE) {
        return CapturePhotosStateCapturingMultiplePhotos;
    }
    return canTakePhoto() ? CapturePhotosStateIdle : CapturePhotosStateDisabled;
}

void SimulatedCameraControl::setPhotoCaptureMode(MavlinkCameraControlInterface::PhotoCaptureMode photoCaptureMode)
{
    if (photoCaptureMode == PHOTO_CAPTURE_TIMELAPSE) {
        qCWarning(SimulatedCameraControlLog) << "Time lapse capture not supported by simulated camera";
    }
}
