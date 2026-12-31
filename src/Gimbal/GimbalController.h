#pragma once

#include <chrono>

#include <QtQmlIntegration/qqmlintegration.h>

#include "Gimbal.h"
#include "MAVLinkMessageType.h"
#include "QGCVideoStreamInfo.h"
#include "ScheduledTask.h"
#include "VehicleTypes.h"

class Joystick;
class MavlinkCameraControlInterface;
class QmlObjectListModel;
class Vehicle;

class GimbalController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
    Q_MOC_INCLUDE("QmlObjectListModel.h")

    friend class GimbalControllerDiscoveryTest;

    // clang-format off
    Q_PROPERTY(QmlObjectListModel* gimbals READ gimbals CONSTANT)

    Q_PROPERTY(Gimbal*     activeGimbal      READ activeGimbal      WRITE setActiveGimbal NOTIFY activeGimbalChanged)
    Q_PROPERTY(int         activeGimbalIndex READ activeGimbalIndex                       NOTIFY activeGimbalChanged)
    Q_PROPERTY(QStringList gimbalLabels      READ gimbalLabels                            NOTIFY gimbalLabelsChanged)
    Q_PROPERTY(bool        hasGimbalChoice   READ hasGimbalChoice                         NOTIFY gimbalLabelsChanged)
    // clang-format on

public:
    GimbalController(Vehicle* vehicle);
    ~GimbalController();

    static void setJoystickEnabled(Joystick& joystick, Vehicle& vehicle, bool enabled);

    // These are public for creating unit tests
    static constexpr int kStopRepeatIntervalMs = 100;  ///< Between the stops for a gimbal that turns as another becomes the active one

    static constexpr std::chrono::milliseconds kRateResend{500};
    static constexpr std::chrono::milliseconds kStatusRequestSpacing{1000};
    /// Set before discovery or motion, while no rate command is pending.
    void setScheduler(RuntimeScheduler& scheduler);

    Gimbal* activeGimbal() const { return _activeGimbal; }
    QmlObjectListModel* gimbals() const { return _gimbals; }

    /// The current camera's gimbal becomes the active one as that camera is selected, or as its gimbal is found.
    void setActiveGimbal(Gimbal* gimbal);

    /// In gimbals() and gimbalLabels()
    int activeGimbalIndex() const;
    /// For the user, each of gimbals(): the cameras on it, else its own name and ids.
    QStringList gimbalLabels() const;
    /// Selecting a camera doesn't reach every gimbal: there are several, and one has no camera that is known to be on it.
    bool hasGimbalChoice() const;

    void sendPitchYawFlags(uint32_t flags);
    /// Points the gimbal at a spot of a camera's picture.
    /// @param x -1 at the left edge of the picture to 1 at the right
    /// @param y -1 at the bottom of the picture to 1 at the top
    /// @param stream the stream of the vehicle's that the picture is of. Null: the current camera's current one.
    /// @param pictureOnSide the picture is shown a quarter turn from how the camera sends it
    Q_INVOKABLE void pointAtPicture(float x, float y, QGCVideoStreamInfo* stream = nullptr, bool pictureOnSide = false);
    /// Moves the gimbal to the right at @p x and up at @p y, each -1 to 1 of the maximum drag speed and limited to
    /// that, until told otherwise. Not resent here: the caller repeats it for as long as the drag lasts.
    Q_INVOKABLE void dragPicture(float x, float y);
    Q_INVOKABLE void sendPitchBodyYaw(float pitch, float yaw, bool showError = true);
    Q_INVOKABLE void sendPitchAbsoluteYaw(float pitch, float yaw, bool showError = true);
    Q_INVOKABLE void setGimbalRetract(bool set);
    Q_INVOKABLE void setGimbalYawLock(bool set);
    Q_INVOKABLE void acquireGimbalControl();
    Q_INVOKABLE void releaseGimbalControl();
    Q_INVOKABLE void sendRate();

    /// Send gimbal attitude rates directly without using active gimbal's rate properties
    /// @param pitch_rate_deg_s Pitch rate in degrees per second
    /// @param yaw_rate_deg_s Yaw rate in degrees per second
    Q_INVOKABLE void sendGimbalRate(float pitch_rate_deg_s, float yaw_rate_deg_s);

    /// Ends the movement by gimbalPitchStart() and gimbalYawStart(), for when their stops can't arrive any more.
    /// Does nothing without one, and never asks for control.
    void stopRates();

signals:
    void activeGimbalChanged();
    void gimbalLabelsChanged();
    void showAcquireGimbalControlPopup();  // This triggers a popup in QML asking the user for aproval to take control

public slots:
    // These slots are conected with joysticks for button control
    void gimbalYawLock(bool yawLock) { setGimbalYawLock(yawLock); }
    Q_INVOKABLE void centerGimbal();
    Q_INVOKABLE void tilt90Gimbal();
    void gimbalPitchStart(int direction);
    void gimbalYawStart(int direction);
    void gimbalPitchStop();
    void gimbalYawStop();

private slots:
    void _initialConnectCompleted();
    void _cameraManagerChanged();
    void _currentCameraChanged();
    void _mavlinkMessageReceived(const mavlink_message_t& message);
    void _rateSenderTimeout();

private:
    struct GimbalPairId
    {
        GimbalPairId() = default;
        GimbalPairId(uint8_t _managerCompid, uint8_t _deviceId)
            : managerCompid(_managerCompid)
            , deviceId(_deviceId)
        {}

        // In order to use this as a key, we need to implement <,
        bool operator<(const GimbalPairId& other) const
        {
            // We compare managerCompid primarily, if they are equal, we compare the deviceId
            if (managerCompid < other.managerCompid) {
                return true;
            } else if (managerCompid > other.managerCompid) {
                return false;
            } else if (deviceId < other.deviceId) {
                return true;
            } else {
                return false;
            }
        }

        bool operator==(const GimbalPairId& other) const { return (managerCompid == other.managerCompid) && (deviceId == other.deviceId); }

        uint8_t managerCompid = 0;
        uint8_t deviceId = 0;
    };

    /// @return true if a request was sent; false if skipped (another request is in flight)
    bool _requestGimbalInformation(uint8_t compid);
    static void _requestMessageResultHandler(void* resultHandlerData, MAV_RESULT result, VehicleTypes::RequestMessageResultHandlerFailureCode_t failureCode,
                                             const mavlink_message_t& message);
    static void _requestDeviceInformationResultHandler(void* resultHandlerData, MAV_RESULT result, VehicleTypes::RequestMessageResultHandlerFailureCode_t failureCode,
                                                       const mavlink_message_t& message);
    void _handleHeartbeat(const mavlink_message_t& message);
    void _handleGimbalManagerInformation(const mavlink_message_t& message);
    void _handleGimbalManagerStatus(const mavlink_message_t& message);
    void _handleGimbalDeviceAttitudeStatus(const mavlink_message_t& message);
    void _handleGimbalDeviceInformation(const mavlink_message_t& message);
    void _checkComplete(Gimbal& gimbal, GimbalPairId pairId);
    /// The gimbal @p camera is on; null when it reports none, or one that isn't found or can't be told from another.
    Gimbal* _gimbalOf(const MavlinkCameraControlInterface* camera) const;
    /// The names of the cameras on @p gimbal.
    QStringList _cameraNames(const Gimbal* gimbal) const;
    /// Whether a command may move the gimbal. Call it only to send one: it ends the tracking by the vehicle's cameras,
    /// which move the gimbal too.
    bool _tryGetGimbalControl();
    bool _yawInVehicleFrame(uint32_t flags);
    static bool _gcsSystemIdSupportsGimbalControl();
    static void _showGcsSystemIdUnsupportedMessage();

    void _sendGimbalAttitudeRates(Gimbal* gimbal, float pitch_rate_deg_s, float yaw_rate_deg_s);
    void _stopActiveGimbal();
    /// Forgets the active gimbal's rates, for a command that supersedes them. Sends nothing.
    void _endRates();

    RuntimeScheduler* _scheduler = RuntimeScheduler::orDefault(nullptr, this);
    ScheduledTask _rateSender{_scheduler, this};
    Vehicle* _vehicle = nullptr;
    Gimbal* _activeGimbal = nullptr;
    bool _activeGimbalTurning = false;          ///< The last rates sent to it, by a drag too, were not a stop
    int _pendingInformationRequestCompId = -1;  ///< compid of in-flight GIMBAL_MANAGER_INFORMATION request, -1 if none

    struct PotentialGimbalManager
    {
        unsigned requestGimbalManagerInformationRetries = 6;
        bool receivedGimbalManagerInformation = false;
    };
    QMap<uint8_t, PotentialGimbalManager> _potentialGimbalManagers;  // key is compid

    QMap<GimbalPairId, Gimbal*> _potentialGimbals;
    QmlObjectListModel* _gimbals = nullptr;
    bool _initialConnectComplete = false;
    bool _gcsSystemIdUnsupportedMessageShown = false;  ///< Rate commands retry continuously; warn only once

    static constexpr const char* _gimbalFactGroupNamePrefix = "gimbal";
};
