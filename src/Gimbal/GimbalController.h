#pragma once

#include <QtCore/QTimer>
#include <QtQmlIntegration/QtQmlIntegration>

#include "Gimbal.h"
#include "MAVLinkMessageType.h"
#include "VehicleTypes.h"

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

    Q_PROPERTY(Gimbal* activeGimbal READ activeGimbal WRITE setActiveGimbal NOTIFY activeGimbalChanged)
    // clang-format on

public:
    GimbalController(Vehicle* vehicle);
    ~GimbalController();

    // These are public for creating unit tests
    static constexpr int kRateResendIntervalMs = 500;     ///< Rate command resend period while an axis is moving
    static constexpr int kTestRateResendIntervalMs = 50;  ///< Shortened rate resend period in unit tests
    /// Minimum time between GIMBAL_MANAGER_STATUS interval requests, per gimbal
    static constexpr int kStatusRequestSpacingMs = 1000;
    static constexpr int kTestStatusRequestSpacingMs = 50;  ///< Shortened status request spacing in unit tests

    Gimbal* activeGimbal() const { return _activeGimbal; }
    QmlObjectListModel* gimbals() const { return _gimbals; }

    void setActiveGimbal(Gimbal* gimbal);

    void sendPitchYawFlags(uint32_t flags);
    Q_INVOKABLE void gimbalOnScreenControl(float panpct, float tiltpct, bool clickAndPoint, bool clickAndDrag, bool rateControl, bool retract = false, bool neutral = false,
                                           bool yawlock = false);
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

signals:
    void activeGimbalChanged();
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
    bool _tryGetGimbalControl();
    bool _yawInVehicleFrame(uint32_t flags);
    static bool _gcsSystemIdSupportsGimbalControl();
    static void _showGcsSystemIdUnsupportedMessage();

    void _sendGimbalAttitudeRates(float pitch_rate_deg_s, float yaw_rate_deg_s);

    QTimer _rateSenderTimer;
    Vehicle* _vehicle = nullptr;
    Gimbal* _activeGimbal = nullptr;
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
