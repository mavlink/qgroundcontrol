#include "MavlinkCameraControlInterface.h"

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(CameraControlLog, "Camera.MavlinkCameraControlInterface")
QGC_LOGGING_CATEGORY(CameraControlVerboseLog, "Camera.MavlinkCameraControlInterface:verbose")

MavlinkCameraControlInterface::MavlinkCameraControlInterface(Vehicle* vehicle, QObject* parent)
    : FactGroup(0, parent, true /* ignore camel case */)
    , _vehicle(vehicle)
{
    qCDebug(CameraControlLog) << this;
}

MavlinkCameraControlInterface::~MavlinkCameraControlInterface()
{
    qCDebug(CameraControlLog) << this;
}

QString MavlinkCameraControlInterface::recordTimeToString(quint32 milliseconds)
{
    const quint32 seconds = milliseconds / 1000;
    const quint32 hours = seconds / 3600;
    const QString minutesSeconds = QStringLiteral("%1:%2").arg((seconds / 60) % 60, 2, 10, QLatin1Char('0')).arg(seconds % 60, 2, 10, QLatin1Char('0'));
    return hours > 0 ? QStringLiteral("%1:%2").arg(hours).arg(minutesSeconds) : minutesSeconds;
}

QString MavlinkCameraControlInterface::captureImageStatusToStr(uint8_t image_status)
{
    switch (image_status) {
    case PHOTO_CAPTURE_IDLE:
        return QStringLiteral("Idle");
    case PHOTO_CAPTURE_IN_PROGRESS:
        return QStringLiteral("Capturing");
    case PHOTO_CAPTURE_INTERVAL_IDLE:
        return QStringLiteral("Idle: Interval set");
    case PHOTO_CAPTURE_INTERVAL_IN_PROGRESS:
        return QStringLiteral("Capturing: Interval set");
    default:
        return QStringLiteral("Unknown");
    }
}

QString MavlinkCameraControlInterface::captureVideoStatusToStr(uint8_t video_status)
{
    switch (video_status) {
    case VIDEO_CAPTURE_STATUS_STOPPED:
        return QStringLiteral("Idle");
    case VIDEO_CAPTURE_STATUS_RUNNING:
        return QStringLiteral("Capturing");
    default:
        return QStringLiteral("Unknown");
    }
}

QString MavlinkCameraControlInterface::storageStatusToStr(uint8_t status)
{
    switch (status) {
    case STORAGE_STATUS_EMPTY:
        return QStringLiteral("Empty");
    case STORAGE_STATUS_UNFORMATTED:
        return QStringLiteral("Unformatted");
    case STORAGE_STATUS_READY:
        return QStringLiteral("Ready");
    case STORAGE_STATUS_NOT_SUPPORTED:
        return QStringLiteral("Not Supported");
    default:
        return QStringLiteral("Unknown");
    }
}

QString MavlinkCameraControlInterface::cameraModeToStr(CameraMode mode)
{
    switch (mode) {
    case CAM_MODE_UNDEFINED:
        return QStringLiteral("CAM_MODE_UNDEFINED");
    case CAM_MODE_PHOTO:
        return QStringLiteral("CAM_MODE_PHOTO");
    case CAM_MODE_VIDEO:
        return QStringLiteral("CAM_MODE_VIDEO");
    case CAM_MODE_SURVEY:
        return QStringLiteral("CAM_MODE_SURVEY");
    default:
        return QStringLiteral("Unknown");
    }
}
