#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QMap>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

#include "MAVLinkMessageType.h"
#include "QmlObjectListModel.h"

class Vehicle;

class CameraMetaData;
class Joystick;
class MavlinkCameraControlInterface;
class QGCCameraManagerTest;
class QGCVideoStreamInfo;
class RuntimeScheduler;
class SimulatedCameraControl;

/// \brief Camera Manager
///
class QGCCameraManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
    Q_MOC_INCLUDE("Joystick.h")
    Q_MOC_INCLUDE("MavlinkCameraControlInterface.h")

    // clang-format off
    Q_PROPERTY(QmlObjectListModel*            cameras               READ cameras                                      NOTIFY camerasChanged)
    Q_PROPERTY(QStringList                    cameraLabels          READ cameraLabels                                 NOTIFY cameraLabelsChanged)
    Q_PROPERTY(MavlinkCameraControlInterface* currentCameraInstance READ currentCameraInstance                        NOTIFY currentCameraChanged)
    Q_PROPERTY(int                            currentCamera         READ currentCamera         WRITE setCurrentCamera NOTIFY currentCameraChanged)
    // clang-format on

#ifdef QGC_UNITTEST_BUILD
    friend class QGCCameraManagerTest;
#endif

public:
    explicit QGCCameraManager(Vehicle* vehicle);
    ~QGCCameraManager();

    struct CameraStruct
    {
        CameraStruct(QGCCameraManager* manager_, uint8_t compID_, Vehicle* vehicle_);
        ~CameraStruct();

        bool infoReceived = false;
        uint8_t compID = 0;
        int retryCount = 0;
        QElapsedTimer lastHeartbeat;
        QTimer backoffTimer;
        Vehicle* vehicle;  ///< Raw pointer is safe: CameraStruct is owned by QGCCameraManager which is a child of Vehicle
        QPointer<QGCCameraManager> manager;

    private:
        Q_DISABLE_COPY_MOVE(CameraStruct)
    };

    /// Stable context passed as opaque handler data to async camera info request
    /// callbacks. Owned by the manager and kept alive for its full lifetime so a
    /// callback firing after the CameraStruct was deleted (lost camera) never
    /// dereferences freed memory (issue #13251).
    struct CameraInfoRequestContext
    {
        QPointer<QGCCameraManager> manager;
        uint8_t compID = 0;
    };

    /// Returns the lazily created, manager-lifetime context for compId.
    CameraInfoRequestContext* cameraInfoContext(uint8_t compId);

    QmlObjectListModel* cameras() { return &_cameras; }
    const QmlObjectListModel* cameras() const { return &_cameras; }
    /// cameraLabel() of each of cameras().
    QStringList cameraLabels() const;
    /// @p camera's model name, with its component id after it while another camera has the same name.
    QString cameraLabel(const MavlinkCameraControlInterface* camera) const;
    int currentCamera() const { return _currentCameraIndex; }
    MavlinkCameraControlInterface* currentCameraInstance();
    void setCurrentCamera(int sel);
    /// Starts the camera and stream step interval on a clock that must outlive the manager.
    void setStepScheduler(RuntimeScheduler& scheduler);
    /// Ends the tracking of every camera that tracks a target, for something else to move the gimbal.
    void stopTracking();
    QGCVideoStreamInfo* currentStreamInstance();

    const QVariantList& cameraList() const;

    Vehicle* vehicle() const { return _vehicle; }

    CameraStruct* findCameraStruct(uint8_t compId) const { return _cameraInfoRequest.value(QString::number(compId), nullptr); }

    Q_INVOKABLE void requestCameraFovForComp(int compId);

signals:
    void camerasChanged();
    void cameraLabelsChanged();
    void currentCameraChanged();
    void streamChanged();

protected slots:
    void _vehicleReady(bool ready);
    void _mavlinkMessageReceived(const mavlink_message_t& message);
    void _activeJoystickChanged(Joystick* joystick);
    void _stepZoom(int direction);
    void _startZoom(int direction);
    void _stopZoom();
    void _stepFocus(int direction);
    void _startFocus(int direction);
    void _stopFocus();
    void _stepCamera(int direction);
    void _stepStream(int direction);
    void _checkForLostCameras();
    void _triggerCamera();
    void _startVideoRecording();
    void _stopVideoRecording();
    void _toggleVideoRecording();

private slots:
    void _initialConnectCompleted();

private:
    MavlinkCameraControlInterface* _findCamera(int id);
    void _requestCameraInfo(CameraStruct* cameraInfo);
    void _handleHeartbeat(const mavlink_message_t& message);
    void _handleCameraInfo(const mavlink_message_t& message);
    void _handleStorageInformation(const mavlink_message_t& message);
    void _handleCameraSettings(const mavlink_message_t& message);
    void _handleParamExtAck(const mavlink_message_t& message);
    void _handleParamExtValue(const mavlink_message_t& message);
    void _handleCameraCaptureStatus(const mavlink_message_t& message);
    void _handleVideoStreamInformation(const mavlink_message_t& message);
    void _handleVideoStreamStatus(const mavlink_message_t& message);
    void _handleBatteryStatus(const mavlink_message_t& message);
    void _handleTrackingImageStatus(const mavlink_message_t& message);
    void _addCameraControlToLists(MavlinkCameraControlInterface* cameraControl);
    void _handleCameraFovStatus(const mavlink_message_t& message);
    bool _beginStep();

    Vehicle* _vehicle;  ///< Raw pointer is safe: QGCCameraManager is a QObject child of Vehicle, so Vehicle always outlives us
    QPointer<SimulatedCameraControl> _simulatedCameraControl;
    QPointer<Joystick> _activeJoystick;
    bool _vehicleReadyState = false;
    int _currentTask = 0;
    QmlObjectListModel _cameras;
    int _currentCameraIndex = 0;
    QElapsedTimer _lastZoomChange;
    QElapsedTimer _lastFocusChange;
    RuntimeScheduler* _stepScheduler;
    qint64 _lastCameraChangeMs;
    QTimer _camerasLostHeartbeatTimer;
    QMap<QString, CameraStruct*> _cameraInfoRequest;
    QHash<uint8_t, CameraInfoRequestContext*> _cameraInfoContexts;
    static QVariantList _cameraList;
    bool _initialConnectComplete = false;
    int _silentTimeoutMs = 5000;  ///< A camera without heartbeats for this long is lost. Shortened by tests.
};
