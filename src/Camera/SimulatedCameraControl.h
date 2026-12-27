#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QTimer>

#include "MavlinkCameraControlInterface.h"
#include "QmlObjectListModel.h"

class QGCVideoStreamInfo;
class Vehicle;

/// \brief Creates a simulated Camera Control which supports:
///
///     Video record if a manual stream is available
///     Photo capture using DO_DIGICAM_CONTROL if the setting is enabled
///     It does not support time lapse capture
///
class SimulatedCameraControl final : public MavlinkCameraControlInterface
{
    Q_OBJECT

public:
    explicit SimulatedCameraControl(Vehicle* vehicle, QObject* parent = nullptr);
    ~SimulatedCameraControl() override;

    void setCameraModeVideo() override;
    void setCameraModePhoto() override;
    void toggleCameraMode() override;
    bool takePhoto() override;
    bool startVideoRecording() override;
    bool stopVideoRecording() override;
    bool toggleVideoRecording() override;
    void resetSettings() override {}
    void formatCard(int id = 1) override { Q_UNUSED(id); }
    void stepZoom(int /*direction*/) override {}
    void startZoom(int /*direction*/) override {}
    void stopZoom() override {}
    void stepFocus(int /*direction*/) override {}
    void startFocus(int /*direction*/) override {}
    void stopFocus() override {}
    void stopStream() override {}
    bool stopTakePhoto() override { return false; }
    void resumeStream() override {}
    void startTrackingRect(QRectF /*rec*/) override {}
    void startTrackingPoint(QPointF /*point*/, double /*radius*/) override {}
    void stopTracking() override {}
    void toggleTracking() override {}

    int version() const override { return 0; }
    QString modelName() const override { return QStringLiteral("Simulated Camera"); }
    QString vendor() const override { return QStringLiteral("QGroundControl"); }
    QString firmwareVersion() const override { return QStringLiteral("1.0"); }
    qreal focalLength() const override { return qQNaN(); }
    QSizeF sensorSize() const override { return QSizeF(qQNaN(), qQNaN()); }
    QSizeF fieldOfView(const QGCVideoStreamInfo* /*stream*/) const override { return QSizeF(); }
    QSize resolution() const override { return QSize(0, 0); }
    bool canRecordVideo() const override;
    bool canTakePhoto() const override;
    bool hasModes() const override;
    bool hasZoom() const override { return false; }
    bool hasFocus() const override { return false; }
    bool hasTracking() const override { return false; }
    bool supportsTrackingPoint() const override { return false; }
    bool supportsTrackingRect() const override { return false; }
    bool hasVideoStream() const override;
    bool hasImageCapture() const override { return false; }
    bool hasVideoCapture() const override { return false; }
    bool photosInVideoMode() const override { return true; }
    bool videoInPhotoMode() const override { return false; }
    CaptureVideoState captureVideoState() const override;
    CapturePhotosState capturePhotosState() const override;

    int compID() const override { return 0; }
    bool isBasic() const override { return true; }
    StorageStatus storageStatus() const override { return STORAGE_NOT_SUPPORTED; }
    QStringList activeSettings() const override { return QStringList(); }
    quint32 storageFree() const override { return 0; }
    QString storageFreeStr() const override { return QString(); }
    quint32 storageTotal() const override { return 0; }
    int batteryRemaining() const override { return -1; }
    QString batteryRemainingStr() const override { return QString(); }
    bool paramComplete() const override { return true; }
    qreal zoomLevel() const override { return 1.0; }
    qreal focusLevel() const override { return 1.0; }

    QmlObjectListModel* streams() override { return &_streams; }
    QGCVideoStreamInfo* currentStreamInstance() override { return nullptr; }
    QGCVideoStreamInfo* thermalStreamInstance() override { return nullptr; }
    int currentStream() const override { return 0; }
    void setCurrentStream(int /*stream*/) override {}

    void setExtraStreams(const QList<quint8>& /*streamIds*/) override {}
    bool autoStream() const override { return false; }
    quint32 recordTime() const override;
    QString recordTimeStr() const override;

    Fact* exposureMode() override { return nullptr; }
    Fact* ev() override { return nullptr; }
    Fact* iso() override { return nullptr; }
    Fact* shutterSpeed() override { return nullptr; }
    Fact* aperture() override { return nullptr; }
    Fact* wb() override { return nullptr; }
    Fact* mode() override { return nullptr; }

    QStringList streamLabels() const override { return QStringList(); }

    ThermalViewMode thermalMode() const override { return THERMAL_OFF; }
    void setThermalMode(ThermalViewMode /*mode*/) override {}
    double thermalOpacity() const override { return 0.0; }
    void setThermalOpacity(double /*val*/) override {}

    void setZoomLevel(qreal /*level*/) override {}
    void setFocusLevel(qreal /*level*/) override {}
    void setCameraMode(CameraMode cameraMode) override;
    void setPhotoCaptureMode(PhotoCaptureMode mode) override;
    void setPhotoLapse(qreal /*interval*/) override {}
    void setPhotoLapseCount(int /*count*/) override {}

    TrackingState trackingState() const override { return TRACKING_OFF; }

    bool trackingImageIsActive() const override { return false; }
    bool trackingImageIsPoint() const override { return false; }
    QRectF trackingImageRect() const override { return QRectF(); }
    QPointF trackingImagePoint() const override { return QPointF(); }
    qreal trackingImageRadius() const override { return 0.0; }

    void factChanged(Fact* /*pFact*/) override {};
    bool incomingParameter(Fact* /*pFact*/, QVariant& /*newValue*/) override { return false; }
    bool validateParameter(Fact* /*pFact*/, QVariant& /*newValue*/) override { return false; }

    void handleBatteryStatus(const mavlink_battery_status_t& /*bs*/) override {}
    void handleCameraCaptureStatus(const mavlink_camera_capture_status_t& /*cameraCaptureStatus*/) override {}
    void handleParamExtAck(const mavlink_param_ext_ack_t& /*paramExtAck*/) override {}
    void handleParamExtValue(const mavlink_param_ext_value_t& /*paramExtValue*/) override {}
    void handleCameraFovStatus(const mavlink_camera_fov_status_t& /*fovStatus*/) override {}
    void handleCameraSettings(const mavlink_camera_settings_t& /*settings*/) override {}
    void handleStorageInformation(const mavlink_storage_information_t& /*storageInformation*/) override {}
    void handleTrackingImageStatus(const mavlink_camera_tracking_image_status_t& /*trackingImageStatus*/) override {}
    void handleVideoStreamInformation(const mavlink_video_stream_information_t& /*videoStreamInformation*/) override {}
    void handleVideoStreamStatus(const mavlink_video_stream_status_t& /*videoStreamStatus*/) override {}

protected slots:
    void _paramDone() override {};

private:
    void _setCameraMode(CameraMode mode);

    QElapsedTimer _videoRecordTimeElapsedTimer;
    QmlObjectListModel _streams;  ///< Always empty
};
