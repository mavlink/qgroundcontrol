#include "GimbalController.h"

#include <cmath>
#include <cstring>

#include <QtCore/QPointer>
#include <QtCore/QSizeF>
#include <QtCore/QtMath>

#include "AppMessages.h"
#include "Gimbal.h"
#include "GimbalControllerSettings.h"
#include "Joystick.h"
#include "MAVLinkLib.h"
#include "MAVLinkProtocol.h"
#include "MavlinkCameraControlInterface.h"
#include "ParameterManager.h"
#include "QGCCameraManager.h"
#include "QGCLoggingCategory.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

QGC_LOGGING_CATEGORY(GimbalControllerLog, "Gimbal.GimbalController")

GimbalController::GimbalController(Vehicle* vehicle)
    : QObject(vehicle)
    , _vehicle(vehicle)
    , _gimbals(new QmlObjectListModel(this))
{
    qCDebug(GimbalControllerLog) << this;

    (void) connect(_vehicle, &Vehicle::initialConnectComplete, this, &GimbalController::_initialConnectCompleted, Qt::UniqueConnection);
    (void) connect(_vehicle, &Vehicle::mavlinkMessageReceived, this, &GimbalController::_mavlinkMessageReceived);
    (void) connect(_vehicle, &Vehicle::cameraManagerChanged, this, &GimbalController::_cameraManagerChanged);
}

void GimbalController::setScheduler(RuntimeScheduler& scheduler)
{
    _rateSender.setScheduler(scheduler);
    _scheduler = &scheduler;
}

GimbalController::~GimbalController()
{
    qCDebug(GimbalControllerLog) << this;
}

void GimbalController::_initialConnectCompleted()
{
    _initialConnectComplete = true;
}

void GimbalController::setActiveGimbal(Gimbal* gimbal)
{
    if (!gimbal) {
        qCCritical(GimbalControllerLog) << "Set active gimbal: attempted to set a nullptr, returning";
        return;
    }

    if (gimbal != _activeGimbal) {
        qCDebug(GimbalControllerLog) << "Set active gimbal:" << gimbal;
        if (_activeGimbalTurning) {
            // Rates go to the active gimbal only: the former one would get no stop.
            _stopActiveGimbal();
            // The message has no acknowledgement and may get lost.
            for (const int repeat : {1, 2}) {
                (void) _scheduler->schedule(this, std::chrono::milliseconds(repeat * kStopRepeatIntervalMs), [this, former = QPointer<Gimbal>(_activeGimbal)] {
                    if (former && (former != _activeGimbal)) {
                        _sendGimbalAttitudeRates(former, 0.0f, 0.0f);
                    }
                });
            }
        }
        _activeGimbal = gimbal;
        emit activeGimbalChanged();
    }
}

void GimbalController::_cameraManagerChanged()
{
    if (QGCCameraManager* const cameraManager = _vehicle->cameraManager()) {
        (void) connect(cameraManager, &QGCCameraManager::currentCameraChanged, this, &GimbalController::_currentCameraChanged);
        (void) connect(cameraManager, &QGCCameraManager::cameraLabelsChanged, this, &GimbalController::gimbalLabelsChanged);
    }
}

void GimbalController::_currentCameraChanged()
{
    if (Gimbal* const gimbal = _gimbalOf(_vehicle->cameraManager()->currentCameraInstance())) {
        setActiveGimbal(gimbal);
    }
}

Gimbal* GimbalController::_gimbalOf(const MavlinkCameraControlInterface* camera) const
{
    if (!camera || (camera->gimbalDeviceId() == 0)) {
        return nullptr;
    }
    Gimbal* found = nullptr;
    bool ambiguous = false;
    for (int i = 0; i < _gimbals->count(); i++) {
        auto* const gimbal = _gimbals->value<Gimbal*>(i);
        if (gimbal->deviceId()->rawValue().toUInt() != camera->gimbalDeviceId()) {
            continue;
        }
        if (gimbal->managerCompid()->rawValue().toInt() == camera->compID()) {
            return gimbal;
        }
        // Several managers may each have a gimbal with an id from 1 to 6.
        ambiguous = (found != nullptr);
        found = gimbal;
    }
    return ambiguous ? nullptr : found;
}

QStringList GimbalController::_cameraNames(const Gimbal* gimbal) const
{
    QStringList names;
    if (QGCCameraManager* const cameraManager = _vehicle->cameraManager()) {
        for (int i = 0; i < cameraManager->cameras()->count(); i++) {
            const auto* const camera = cameraManager->cameras()->value<MavlinkCameraControlInterface*>(i);
            if (camera && (_gimbalOf(camera) == gimbal)) {
                names.append(cameraManager->cameraLabel(camera));
            }
        }
    }
    return names;
}

int GimbalController::activeGimbalIndex() const
{
    return _gimbals->indexOf(_activeGimbal);
}

QStringList GimbalController::gimbalLabels() const
{
    QStringList labels;
    for (int i = 0; i < _gimbals->count(); i++) {
        auto* const gimbal = _gimbals->value<Gimbal*>(i);
        const QStringList cameraNames = _cameraNames(gimbal);
        // The manager's id as well, which tells the gimbals of different managers apart
        const QString ids = QStringLiteral("%1-%2").arg(gimbal->managerCompid()->rawValue().toUInt()).arg(gimbal->deviceId()->rawValue().toUInt());
        if (!cameraNames.isEmpty()) {
            labels.append(cameraNames.join(QStringLiteral(", ")));
        } else if (!gimbal->deviceName().isEmpty()) {
            labels.append(QStringLiteral("%1 (%2)").arg(gimbal->deviceName(), ids));
        } else {
            labels.append(tr("Gimbal %1").arg(ids));
        }
    }
    return labels;
}

bool GimbalController::hasGimbalChoice() const
{
    if (_gimbals->count() < 2) {
        return false;
    }
    for (int i = 0; i < _gimbals->count(); i++) {
        if (_cameraNames(_gimbals->value<Gimbal*>(i)).isEmpty()) {
            return true;
        }
    }
    return false;
}

void GimbalController::_mavlinkMessageReceived(const mavlink_message_t& message)
{
    if (!_initialConnectComplete) {
        return;
    }

    switch (message.msgid) {
    case MAVLINK_MSG_ID_HEARTBEAT:
        _handleHeartbeat(message);
        break;
    case MAVLINK_MSG_ID_GIMBAL_MANAGER_INFORMATION:
        _handleGimbalManagerInformation(message);
        break;
    case MAVLINK_MSG_ID_GIMBAL_MANAGER_STATUS:
        _handleGimbalManagerStatus(message);
        break;
    case MAVLINK_MSG_ID_GIMBAL_DEVICE_ATTITUDE_STATUS:
        _handleGimbalDeviceAttitudeStatus(message);
        break;
    case MAVLINK_MSG_ID_GIMBAL_DEVICE_INFORMATION:
        _handleGimbalDeviceInformation(message);
        break;
    default:
        break;
    }
}

void GimbalController::_handleHeartbeat(const mavlink_message_t& message)
{
    if (!_potentialGimbalManagers.contains(message.compid)) {
        qCDebug(GimbalControllerLog) << "new potential gimbal manager component:" << message.compid;
    }

    PotentialGimbalManager& gimbalManager = _potentialGimbalManagers[message.compid];

    // Note that we are working over potential gimbal managers here, instead of potential gimbals.
    // This is because we address the gimbal manager by compid, but a gimbal device might have an
    // id different than the message compid it comes from. For more information see https://mavlink.io/en/services/gimbal_v2.html
    if (!gimbalManager.receivedGimbalManagerInformation && (gimbalManager.requestGimbalManagerInformationRetries > 0)) {
        if (_requestGimbalInformation(message.compid)) {
            --gimbalManager.requestGimbalManagerInformationRetries;
        }
    }
}

void GimbalController::_handleGimbalManagerInformation(const mavlink_message_t& message)
{
    mavlink_gimbal_manager_information_t information{};
    mavlink_msg_gimbal_manager_information_decode(&message, &information);

    if (information.gimbal_device_id == 0) {
        qCWarning(GimbalControllerLog) << "_handleGimbalManagerInformation for invalid gimbal device:" << information.gimbal_device_id << ", from component id:" << message.compid;
        return;
    }

    qCDebug(GimbalControllerLog) << "_handleGimbalManagerInformation for gimbal device:" << information.gimbal_device_id << ", component id:" << message.compid;

    const GimbalPairId pairId{message.compid, information.gimbal_device_id};

    auto gimbalIt = _potentialGimbals.find(pairId);
    if (gimbalIt == _potentialGimbals.constEnd()) {
        gimbalIt = _potentialGimbals.insert(pairId, new Gimbal(this));
    }

    Gimbal* const gimbal = gimbalIt.value();
    gimbal->setManagerCompid(message.compid);
    gimbal->setDeviceId(information.gimbal_device_id);
    gimbal->setCapabilityFlags(information.cap_flags);

    if (!gimbal->_receivedGimbalManagerInformation) {
        qCDebug(GimbalControllerLog) << "gimbal manager with compId:" << message.compid << " is responsible for gimbal device:" << information.gimbal_device_id;
    }

    gimbal->_receivedGimbalManagerInformation = true;
    // It is important to flag our potential gimbal manager as well, so we stop requesting gimbal_manger_information message
    PotentialGimbalManager& gimbalManager = _potentialGimbalManagers[message.compid];
    gimbalManager.receivedGimbalManagerInformation = true;

    _checkComplete(*gimbal, pairId);
}

void GimbalController::_handleGimbalManagerStatus(const mavlink_message_t& message)
{
    mavlink_gimbal_manager_status_t status{};
    mavlink_msg_gimbal_manager_status_decode(&message, &status);

    // qCDebug(GimbalControllerLog) << "_handleGimbalManagerStatus for gimbal device:" << status.gimbal_device_id << ", component id:" << message.compid;

    if (status.gimbal_device_id == 0) {
        qCDebug(GimbalControllerLog) << "gimbal manager with compId:" << message.compid << "reported status of gimbal device id:" << status.gimbal_device_id
                                     << "which is not a valid gimbal device id";
        return;
    }

    const GimbalPairId pairId{message.compid, status.gimbal_device_id};

    auto gimbalIt = _potentialGimbals.find(pairId);
    if (gimbalIt == _potentialGimbals.constEnd()) {
        gimbalIt = _potentialGimbals.insert(pairId, new Gimbal(this));
    }

    Gimbal* const gimbal = gimbalIt.value();
    if (gimbal->deviceId()->rawValue().toUInt() == 0) {
        gimbal->setDeviceId(status.gimbal_device_id);
    } else if (gimbal->deviceId()->rawValue().toUInt() != status.gimbal_device_id) {
        qCWarning(GimbalControllerLog) << "conflicting GIMBAL_MANAGER_STATUS.gimbal_device_id:" << status.gimbal_device_id;
    }

    if (gimbal->managerCompid()->rawValue().toUInt() == 0) {
        gimbal->setManagerCompid(message.compid);
    } else if (gimbal->managerCompid()->rawValue().toUInt() != message.compid) {
        qCWarning(GimbalControllerLog) << "conflicting GIMBAL_MANAGER_STATUS compid:" << message.compid;
    }

    // Only log this message once
    if (!gimbal->_receivedGimbalManagerStatus) {
        qCDebug(GimbalControllerLog) << "_handleGimbalManagerStatus: gimbal manager with compId" << message.compid << "is responsible for gimbal device" << status.gimbal_device_id;
    }

    gimbal->_receivedGimbalManagerStatus = true;

    const bool haveControl = (status.primary_control_sysid == MAVLinkProtocol::instance()->getSystemId()) && (status.primary_control_compid == MAVLinkProtocol::getComponentId());

    const bool othersHaveControl = !haveControl && (status.primary_control_sysid != 0 && status.primary_control_compid != 0);

    // A takeover can start and end between resends. An unowned gimbal may still be processing our initial request.
    const bool takeover = othersHaveControl && !gimbal->gimbalOthersHaveControl();
    const bool lostControl = (gimbal == _activeGimbal) && (takeover || (gimbal->gimbalHaveControl() && !haveControl));
    const bool promptForControl = lostControl && takeover && _rateSender.active();
    if (lostControl) {
        _endRates();
    }

    gimbal->setGimbalHaveControl(haveControl);
    gimbal->setGimbalOthersHaveControl(othersHaveControl);
    if (promptForControl) {
        emit showAcquireGimbalControlPopup();
    }

    _checkComplete(*gimbal, pairId);
}

void GimbalController::_handleGimbalDeviceAttitudeStatus(const mavlink_message_t& message)
{
    mavlink_gimbal_device_attitude_status_t attitude_status{};
    mavlink_msg_gimbal_device_attitude_status_decode(&message, &attitude_status);

    GimbalPairId pairId{};

    if (attitude_status.gimbal_device_id == 0) {
        // If gimbal_device_id is 0, we must take the compid of the message
        pairId.deviceId = message.compid;

        // We do a reverse lookup here
        const auto foundGimbal =
            std::find_if(_potentialGimbals.begin(), _potentialGimbals.end(), [pairId](Gimbal* gimbal) { return (gimbal->deviceId()->rawValue().toUInt() == pairId.deviceId); });

        if (foundGimbal == _potentialGimbals.constEnd()) {
            qCDebug(GimbalControllerLog) << "_handleGimbalDeviceAttitudeStatus for unknown device id:" << pairId.deviceId << "from component id:" << message.compid;
            return;
        }

        pairId.managerCompid = foundGimbal.key().managerCompid;
    } else if (attitude_status.gimbal_device_id <= 6) {
        // If the gimbal_device_id field is set to 1-6, we must use this device id instead
        pairId.deviceId = attitude_status.gimbal_device_id;
        pairId.managerCompid = message.compid;
    } else {
        // Otherwise, this is invalid and we don't know how to deal with it.
        qCDebug(GimbalControllerLog) << "_handleGimbalDeviceAttitudeStatus for invalid device id: " << attitude_status.gimbal_device_id << " from component id: " << message.compid;
        return;
    }

    auto gimbalIt = _potentialGimbals.find(pairId);
    if (gimbalIt == _potentialGimbals.end()) {
        gimbalIt = _potentialGimbals.insert(pairId, new Gimbal(this));
    }

    Gimbal* const gimbal = gimbalIt.value();

    gimbal->setRetracted((attitude_status.flags & GIMBAL_DEVICE_FLAGS_RETRACT) > 0);
    gimbal->setYawLock((attitude_status.flags & GIMBAL_DEVICE_FLAGS_YAW_LOCK) > 0);
    gimbal->_neutral = (attitude_status.flags & GIMBAL_DEVICE_FLAGS_NEUTRAL) > 0;

    float roll, pitch, yaw;
    mavlink_quaternion_to_euler(attitude_status.q, &roll, &pitch, &yaw);

    gimbal->setAbsoluteRoll(qRadiansToDegrees(roll));
    gimbal->setAbsolutePitch(qRadiansToDegrees(pitch));

    // The two yaw frame flags are mutually exclusive. Both set is malformed: ignore both and fall back to the
    // legacy YAW_LOCK frame semantics with the vehicle's heading.
    constexpr uint16_t kYawFrameFlags = GIMBAL_DEVICE_FLAGS_YAW_IN_VEHICLE_FRAME | GIMBAL_DEVICE_FLAGS_YAW_IN_EARTH_FRAME;
    uint16_t flags = attitude_status.flags;
    const bool yawFrameFlagsInvalid = (flags & kYawFrameFlags) == kYawFrameFlags;
    if (yawFrameFlagsInvalid) {
        flags &= ~kYawFrameFlags;
    }
    if (yawFrameFlagsInvalid != gimbal->_yawFrameFlagsInvalid) {
        gimbal->_yawFrameFlagsInvalid = yawFrameFlagsInvalid;
        if (yawFrameFlagsInvalid) {
            qCWarning(GimbalControllerLog) << "GIMBAL_DEVICE_ATTITUDE_STATUS has both yaw frame flags set, ignoring them for device:" << gimbal->deviceId()->rawValue().toUInt();
        }
    }

    // Spec: delta_yaw (gimbal's own estimate of vehicle heading) is only meaningful when a yaw frame flag is
    // set; NaN means unknown. Without it fall back to the vehicle's heading.
    const bool frameFlagged = (flags & kYawFrameFlags) != 0;
    const bool deltaYawValid = frameFlagged && !std::isnan(attitude_status.delta_yaw);
    const float deltaYawDeg = deltaYawValid ? std::remainder(qRadiansToDegrees(attitude_status.delta_yaw), 360.0f) : qQNaN();
    if (deltaYawValid != gimbal->_deltaYawValid) {
        gimbal->_deltaYawValid = deltaYawValid;
        qCDebug(GimbalControllerLog) << "delta_yaw heading source" << (deltaYawValid ? "available" : "unavailable") << "for device:" << gimbal->deviceId()->rawValue().toUInt();
    }
    gimbal->setDeltaYaw(deltaYawDeg);

    const float headingDeg = deltaYawValid ? deltaYawDeg : _vehicle->heading()->rawValue().toFloat();

    const bool yaw_in_vehicle_frame = _yawInVehicleFrame(flags);
    if (yaw_in_vehicle_frame) {
        const float bodyYaw = qRadiansToDegrees(yaw);
        const float absoluteYaw = std::remainder(bodyYaw + headingDeg, 360.0f);

        gimbal->setBodyYaw(bodyYaw);
        gimbal->setAbsoluteYaw(absoluteYaw);

    } else {
        const float absoluteYaw = qRadiansToDegrees(yaw);
        const float bodyYaw = std::remainder(absoluteYaw - headingDeg, 360.0f);

        gimbal->setBodyYaw(bodyYaw);
        gimbal->setAbsoluteYaw(absoluteYaw);
    }

    gimbal->_receivedGimbalDeviceAttitudeStatus = true;

    _checkComplete(*gimbal, pairId);
}

void GimbalController::_handleGimbalDeviceInformation(const mavlink_message_t& message)
{
    mavlink_gimbal_device_information_t information{};
    mavlink_msg_gimbal_device_information_decode(&message, &information);

    // Build a human-readable name: prefer the user-set custom name, otherwise
    // combine vendor and model. The char arrays are not guaranteed null-terminated.
    const auto toString = [](std::span<const char> field) { return QGCMAVLink::boundedStringField(field).trimmed(); };
    QString name = toString(information.custom_name);
    if (name.isEmpty()) {
        const QString vendor = toString(information.vendor_name);
        const QString model = toString(information.model_name);
        name = QStringLiteral("%1 %2").arg(vendor, model).trimmed();
    }

    if (name.isEmpty()) {
        return;
    }

    // Match to the gimbal. If gimbal_device_id is 1-6 the manager and device
    // share this component id, so the pair is {compid, gimbal_device_id}.
    // Otherwise the device is its own component and its compid is the device id.
    Gimbal* gimbal = nullptr;
    if (information.gimbal_device_id != 0) {
        const auto it = _potentialGimbals.find(GimbalPairId{message.compid, information.gimbal_device_id});
        if (it != _potentialGimbals.constEnd()) {
            gimbal = it.value();
        }
    } else {
        for (Gimbal* const candidate : _potentialGimbals) {
            if (candidate->deviceId()->rawValue().toUInt() == message.compid) {
                gimbal = candidate;
                break;
            }
        }
    }

    if (gimbal) {
        gimbal->setDeviceName(name);
        gimbal->_receivedGimbalDeviceInformation = true;
        qCDebug(GimbalControllerLog) << "gimbal device name:" << name << "for compid:" << message.compid;
    }
}

bool GimbalController::_requestGimbalInformation(uint8_t compid)
{
    qCDebug(GimbalControllerLog) << "_requestGimbalInformation(" << compid << ")";

    if (!_vehicle) {
        return false;
    }
    if (_pendingInformationRequestCompId != -1) {
        qCDebug(GimbalControllerLog) << "_requestGimbalInformation: request already in flight for compid" << _pendingInformationRequestCompId;
        return false;
    }

    // Must go through requestMessage rather than sending MAV_CMD_REQUEST_MESSAGE directly so
    // that it serializes with other request-message users targeting the same component
    // (a raw send collides with theirs in the command queue's duplicate-command check).
    _pendingInformationRequestCompId = compid;
    _vehicle->requestMessage(_requestMessageResultHandler, this, compid, MAVLINK_MSG_ID_GIMBAL_MANAGER_INFORMATION);
    return true;
}

void GimbalController::_requestMessageResultHandler(void* resultHandlerData, MAV_RESULT result, VehicleTypes::RequestMessageResultHandlerFailureCode_t failureCode,
                                                    const mavlink_message_t& message)
{
    Q_UNUSED(message);

    auto* controller = static_cast<GimbalController*>(resultHandlerData);
    controller->_pendingInformationRequestCompId = -1;

    // Success is handled by the normal GIMBAL_MANAGER_INFORMATION message dispatch and
    // failures are retried from _checkComplete, so just log here.
    if (result != MAV_RESULT_ACCEPTED) {
        qCDebug(GimbalControllerLog) << "GIMBAL_MANAGER_INFORMATION request failed - result:" << result << "failureCode:" << failureCode;
    }
}

void GimbalController::_requestDeviceInformationResultHandler(void* resultHandlerData, MAV_RESULT result, VehicleTypes::RequestMessageResultHandlerFailureCode_t failureCode,
                                                              const mavlink_message_t& message)
{
    Q_UNUSED(resultHandlerData);
    Q_UNUSED(message);

    // Success is handled by the normal GIMBAL_DEVICE_INFORMATION message dispatch. The name is
    // optional, so on failure we keep showing the IDs.
    if (result != MAV_RESULT_ACCEPTED) {
        qCDebug(GimbalControllerLog) << "GIMBAL_DEVICE_INFORMATION request failed - result:" << result << "failureCode:" << failureCode;
    }
}

void GimbalController::_checkComplete(Gimbal& gimbal, GimbalPairId pairId)
{
    if (gimbal._isComplete) {
        // Already complete, nothing to do.
        return;
    }

    if (!gimbal._receivedGimbalManagerInformation && gimbal._requestInformationRetries > 0) {
        if (_requestGimbalInformation(pairId.managerCompid)) {
            --gimbal._requestInformationRetries;
        }
    }
    // Limit the rate of set message interval requests, per gimbal
    const qint64 now = _scheduler->nowMs();
    if (!gimbal._receivedGimbalManagerStatus && (gimbal._requestStatusRetries > 0) &&
        ((gimbal._lastStatusRequestMs < 0) || (now - gimbal._lastStatusRequestMs > kStatusRequestSpacing.count()))) {
        gimbal._lastStatusRequestMs = now;
        _vehicle->sendMavCommand(pairId.managerCompid, MAV_CMD_SET_MESSAGE_INTERVAL, false /* no error */, MAVLINK_MSG_ID_GIMBAL_MANAGER_STATUS,
                                 (gimbal._requestStatusRetries > 2) ? 0 : 5000000);  // request default rate, if we don't succeed, last attempt is fixed 0.2 Hz instead
        --gimbal._requestStatusRetries;
        qCDebug(GimbalControllerLog) << "attempt to set GIMBAL_MANAGER_STATUS message at" << (gimbal._requestStatusRetries > 2 ? "default rate" : "0.2 Hz")
                                     << "interval for device:" << gimbal.deviceId()->rawValue().toUInt() << "manager compID:" << pairId.managerCompid
                                     << ", retries remaining:" << gimbal._requestStatusRetries;
    }

    if (!gimbal._receivedGimbalDeviceAttitudeStatus && (gimbal._requestAttitudeRetries > 0) && gimbal._receivedGimbalManagerInformation && (pairId.deviceId != 0)) {
        // We request the attitude directly from the gimbal device component.
        // We can only do that once we have received the gimbal manager information
        // telling us which gimbal device it is responsible for.
        uint8_t gimbalDeviceCompid = pairId.deviceId;
        // If the device ID is 1-6, we need to request the message from the manager itself.
        if (gimbalDeviceCompid <= 6) {
            gimbalDeviceCompid = pairId.managerCompid;
        }
        _vehicle->sendMavCommand(
            gimbalDeviceCompid, MAV_CMD_SET_MESSAGE_INTERVAL, false /* no error */, MAVLINK_MSG_ID_GIMBAL_DEVICE_ATTITUDE_STATUS, 0 /* request default rate */);

        --gimbal._requestAttitudeRetries;
    }

    if (!gimbal._receivedGimbalManagerInformation || !gimbal._receivedGimbalManagerStatus || !gimbal._receivedGimbalDeviceAttitudeStatus) {
        // Not complete yet.
        return;
    }

    gimbal._isComplete = true;

    // Now that discovery is done, make a best-effort request for the gimbal
    // device information, which carries the vendor/model/custom name.
    // If it's never answered (e.g. the SITL gimbal sends empty names),
    // we simply fall back to showing the IDs.
    if (pairId.deviceId != 0) {
        uint8_t gimbalDeviceCompid = pairId.deviceId;
        // If the device ID is 1-6, the device shares the manager's component id.
        if (gimbalDeviceCompid <= 6) {
            gimbalDeviceCompid = pairId.managerCompid;
        }
        // Use requestMessage so it serializes with other request-message users targeting this component.
        _vehicle->requestMessage(_requestDeviceInformationResultHandler, nullptr, gimbalDeviceCompid, MAVLINK_MSG_ID_GIMBAL_DEVICE_INFORMATION);
    }

    // If there is no current active gimbal, set this one as active
    if (!_activeGimbal) {
        setActiveGimbal(&gimbal);
    }

    _gimbals->append(&gimbal);
    // This is needed for new Gimbals telemetry to be available for the user to show in flyview telemetry panel
    _vehicle->_addFactGroup(&gimbal, QStringLiteral("%1%2%3").arg(_gimbalFactGroupNamePrefix).arg(pairId.managerCompid).arg(pairId.deviceId));

    (void) connect(&gimbal, &Gimbal::deviceNameChanged, this, &GimbalController::gimbalLabelsChanged);
    emit gimbalLabelsChanged();
    QGCCameraManager* const cameraManager = _vehicle->cameraManager();
    if (cameraManager && (_gimbalOf(cameraManager->currentCameraInstance()) == &gimbal)) {
        setActiveGimbal(&gimbal);
    }
}

bool GimbalController::_tryGetGimbalControl()
{
    if (!_activeGimbal) {
        qCCritical(GimbalControllerLog) << "_tryGetGimbalControl: active gimbal is nullptr, returning";
        return false;
    }

    if (!_gcsSystemIdSupportsGimbalControl()) {
        if (!_gcsSystemIdUnsupportedMessageShown) {
            _gcsSystemIdUnsupportedMessageShown = true;
            _showGcsSystemIdUnsupportedMessage();
        }
        return false;
    }

    if (_activeGimbal->gimbalOthersHaveControl()) {
        qCDebug(GimbalControllerLog) << "Others in control, showing popup for user to confirm control..";
        emit showAcquireGimbalControlPopup();
        return false;
    } else if (!_activeGimbal->gimbalHaveControl()) {
        // A drag comes here again before the vehicle has answered
        if (!_vehicle->isMavCommandPending(_activeGimbal->managerCompid()->rawValue().toInt(), MAV_CMD_DO_GIMBAL_MANAGER_CONFIGURE)) {
            qCDebug(GimbalControllerLog) << "Nobody in control, acquiring control ourselves..";
            acquireGimbalControl();
        }
    }

    if (QGCCameraManager* const cameraManager = _vehicle->cameraManager()) {
        cameraManager->stopTracking();
    }
    return true;
}

bool GimbalController::_gcsSystemIdSupportsGimbalControl()
{
    // GIMBAL_MANAGER_STATUS reports the controlling system in an 8-bit field, so a wider GCS id can never own
    // the gimbal.
    return MAVLinkProtocol::instance()->getSystemId() <= UINT8_MAX;
}

void GimbalController::_showGcsSystemIdUnsupportedMessage()
{
    QGC::showAppMessage(tr("Gimbal control unavailable. The gimbal can only identify a ground station with a system "
                           "ID from 1 to 255, but this one uses ID %1. Change MAVLink System ID in Application "
                           "Settings > Telemetry to 255 or lower to control the gimbal.")
                            .arg(MAVLinkProtocol::instance()->getSystemId()));
}

bool GimbalController::_yawInVehicleFrame(uint32_t flags)
{
    if ((flags & GIMBAL_DEVICE_FLAGS_YAW_IN_VEHICLE_FRAME) > 0) {
        return true;
    } else if ((flags & GIMBAL_DEVICE_FLAGS_YAW_IN_EARTH_FRAME) > 0) {
        return false;
    } else {
        // For backwards compatibility: if both new flags are 0, yaw lock defines the frame.
        return ((flags & GIMBAL_DEVICE_FLAGS_YAW_LOCK) == 0);
    }
}

void GimbalController::setJoystickEnabled(Joystick& joystick, Vehicle& vehicle, bool enabled)
{
    GimbalController* const controller = vehicle.gimbalController();
    if (!controller) {
        return;
    }
    if (!enabled) {
        controller->stopRates();
        (void) disconnect(&joystick, nullptr, controller, nullptr);
        return;
    }

    (void) connect(&joystick, &Joystick::gimbalYawLock, controller, &GimbalController::gimbalYawLock);
    (void) connect(&joystick, &Joystick::centerGimbal, controller, &GimbalController::centerGimbal);
    (void) connect(&joystick, &Joystick::gimbalPitchStart, controller, &GimbalController::gimbalPitchStart);
    (void) connect(&joystick, &Joystick::gimbalYawStart, controller, &GimbalController::gimbalYawStart);
    (void) connect(&joystick, &Joystick::gimbalPitchStop, controller, &GimbalController::gimbalPitchStop);
    (void) connect(&joystick, &Joystick::gimbalYawStop, controller, &GimbalController::gimbalYawStop);
    (void) connect(&joystick, &QObject::destroyed, controller, &GimbalController::stopRates);
}

void GimbalController::gimbalPitchStart(int direction)
{
    if (!_activeGimbal) {
        qCCritical(GimbalControllerLog) << "gimbalPitchStart: active gimbal is nullptr, returning";
        return;
    }

    const float speed = SettingsManager::instance()->gimbalControllerSettings()->joystickButtonsSpeed()->rawValue().toInt();
    activeGimbal()->setPitchRate(direction * speed);

    sendRate();
}

void GimbalController::gimbalYawStart(int direction)
{
    if (!_activeGimbal) {
        qCCritical(GimbalControllerLog) << "gimbalYawStart: active gimbal is nullptr, returning";
        return;
    }

    const float speed = SettingsManager::instance()->gimbalControllerSettings()->joystickButtonsSpeed()->rawValue().toInt();
    activeGimbal()->setYawRate(direction * speed);
    sendRate();
}

void GimbalController::gimbalPitchStop()
{
    if (!_activeGimbal) {
        qCCritical(GimbalControllerLog) << "gimbalPitchStop: active gimbal is nullptr, returning";
        return;
    }

    if (_activeGimbal->pitchRate() == 0.0f) {
        // Ended already: by another command, or as control was lost
        return;
    }

    activeGimbal()->setPitchRate(0.0f);
    sendRate();
}

void GimbalController::gimbalYawStop()
{
    if (!_activeGimbal) {
        qCCritical(GimbalControllerLog) << "gimbalYawStop: active gimbal is nullptr, returning";
        return;
    }

    if (_activeGimbal->yawRate() == 0.0f) {
        // See gimbalPitchStop.
        return;
    }

    activeGimbal()->setYawRate(0.0f);
    sendRate();
}

void GimbalController::stopRates()
{
    if (!_activeGimbal || ((_activeGimbal->pitchRate() == 0.0f) && (_activeGimbal->yawRate() == 0.0f))) {
        return;
    }

    _stopActiveGimbal();
}

void GimbalController::_stopActiveGimbal()
{
    _endRates();
    if (!_activeGimbal->gimbalOthersHaveControl()) {
        _sendGimbalAttitudeRates(_activeGimbal, 0.0f, 0.0f);
    }
}

void GimbalController::centerGimbal()
{
    if (!_activeGimbal) {
        qCCritical(GimbalControllerLog) << "gimbalYawStep: active gimbal is nullptr, returning";
        return;
    }

    GimbalControllerSettings* settings = SettingsManager::instance()->gimbalControllerSettings();
    const bool preserveYawLock = settings->preserveYawLockOnPositionCommands()->rawValue().toBool();
    if (preserveYawLock && _activeGimbal->yawLock()) {
        // Preserve yaw lock: send command in earth frame with yaw lock flag
        sendPitchAbsoluteYaw(0.0, _vehicle->heading()->rawValue().toFloat(), true);
    } else {
        // Default behavior: send command in body frame (yaw follow)
        sendPitchBodyYaw(0.0, 0.0, true);
    }
}

void GimbalController::tilt90Gimbal()
{
    if (!_activeGimbal) {
        qCDebug(GimbalControllerLog) << "tilt90Gimbal: active gimbal is nullptr, returning";
        return;
    }

    GimbalControllerSettings* settings = SettingsManager::instance()->gimbalControllerSettings();
    const bool preserveYawLock = settings->preserveYawLockOnPositionCommands()->rawValue().toBool();
    if (preserveYawLock && _activeGimbal->yawLock()) {
        // Preserve yaw lock: send command in earth frame with yaw lock flag
        sendPitchAbsoluteYaw(-90.0, _activeGimbal->absoluteYaw()->rawValue().toFloat(), true);
    } else {
        // Default behavior: send command in body frame (yaw follow)
        sendPitchBodyYaw(-90.0, 0.0, true);
    }
}

void GimbalController::pointAtPicture(float x, float y, QGCVideoStreamInfo* stream, bool pictureOnSide)
{
    if (!_activeGimbal) {
        qCCritical(GimbalControllerLog) << "pointAtPicture: active gimbal is nullptr, returning";
        return;
    }

    QGCCameraManager* const cameraManager = _vehicle->cameraManager();
    MavlinkCameraControlInterface* const camera = cameraManager ? cameraManager->currentCameraInstance() : nullptr;
    if (camera && !stream) {
        stream = camera->currentStreamInstance();
    }
    QSizeF fov = camera ? camera->fieldOfView(stream) : QSizeF();
    if (fov.isEmpty()) {
        GimbalControllerSettings* const settings = SettingsManager::instance()->gimbalControllerSettings();
        fov = QSizeF(qBound(1.0, settings->cameraHFov()->rawValue().toDouble(), 179.0), qBound(1.0, settings->cameraVFov()->rawValue().toDouble(), 179.0));
    } else if (pictureOnSide) {
        fov.transpose();
    }

    // The direction of the spot seen from the camera, then turned by the camera's pitch: when the camera looks down,
    // a spot beside the centre is mostly a matter of yaw.
    const double right = x * std::tan(qDegreesToRadians(fov.width() / 2.0));
    const double up = y * std::tan(qDegreesToRadians(fov.height() / 2.0));
    const double pitch = qDegreesToRadians(_activeGimbal->absolutePitch()->rawValue().toDouble());
    const double levelForward = std::cos(pitch) - up * std::sin(pitch);
    const double levelUp = std::sin(pitch) + up * std::cos(pitch);
    const float targetPitch = static_cast<float>(qRadiansToDegrees(std::atan2(levelUp, std::hypot(levelForward, right))));
    const float yawIncrement = static_cast<float>(qRadiansToDegrees(std::atan2(right, levelForward)));
    if (_activeGimbal->yawLock()) {
        sendPitchAbsoluteYaw(targetPitch, _activeGimbal->absoluteYaw()->rawValue().toFloat() + yawIncrement, false);
    } else {
        sendPitchBodyYaw(targetPitch, std::remainder(_activeGimbal->bodyYaw()->rawValue().toFloat() + yawIncrement, 360.0f), false);
    }
}

void GimbalController::dragPicture(float x, float y)
{
    if (!_activeGimbal) {
        qCCritical(GimbalControllerLog) << "dragPicture: active gimbal is nullptr, returning";
        return;
    }
    if (!_tryGetGimbalControl()) {
        return;
    }

    // The drag supersedes the rates of the joystick buttons
    _endRates();

    const float maxSpeed = SettingsManager::instance()->gimbalControllerSettings()->cameraSlideSpeed()->rawValue().toFloat();
    _sendGimbalAttitudeRates(_activeGimbal, qBound(-1.0f, y, 1.0f) * maxSpeed, qBound(-1.0f, x, 1.0f) * maxSpeed);
}

void GimbalController::sendPitchBodyYaw(float pitch, float yaw, bool showError)
{
    if (!_tryGetGimbalControl()) {
        return;
    }

    // An angle target supersedes rate control. absolutePitch is left alone: it is the measured
    // attitude, and pointAtPicture builds its target on it.
    _endRates();

    // qCDebug(GimbalControllerLog) << "sendPitch: " << pitch << " BodyYaw: " << yaw;

    const unsigned flags = GIMBAL_MANAGER_FLAGS_ROLL_LOCK | GIMBAL_MANAGER_FLAGS_PITCH_LOCK | GIMBAL_MANAGER_FLAGS_YAW_IN_VEHICLE_FRAME;

    _vehicle->sendMavCommand(_activeGimbal->managerCompid()->rawValue().toUInt(), MAV_CMD_DO_GIMBAL_MANAGER_PITCHYAW, showError, pitch, yaw, NAN, NAN, flags, 0,
                             _activeGimbal->deviceId()->rawValue().toUInt());
}

void GimbalController::sendPitchAbsoluteYaw(float pitch, float yaw, bool showError)
{
    if (!_tryGetGimbalControl()) {
        return;
    }

    // See sendPitchBodyYaw.
    _endRates();

    if (yaw > 180.0f) {
        yaw -= 360.0f;
    }

    if (yaw < -180.0f) {
        yaw += 360.0f;
    }

    // qCDebug() << "sendPitch: " << pitch << " absoluteYaw: " << yaw;

    const unsigned flags = GIMBAL_MANAGER_FLAGS_ROLL_LOCK | GIMBAL_MANAGER_FLAGS_PITCH_LOCK | GIMBAL_MANAGER_FLAGS_YAW_LOCK | GIMBAL_MANAGER_FLAGS_YAW_IN_EARTH_FRAME;

    _vehicle->sendMavCommand(_activeGimbal->managerCompid()->rawValue().toUInt(), MAV_CMD_DO_GIMBAL_MANAGER_PITCHYAW, showError, pitch, yaw, NAN, NAN, flags, 0,
                             _activeGimbal->deviceId()->rawValue().toUInt());
}

void GimbalController::setGimbalRetract(bool set)
{
    if (!_tryGetGimbalControl()) {
        return;
    }

    uint32_t flags = 0;
    if (set) {
        flags |= GIMBAL_DEVICE_FLAGS_RETRACT;
    } else {
        flags &= ~GIMBAL_DEVICE_FLAGS_RETRACT;
    }

    sendPitchYawFlags(flags);
}

void GimbalController::sendRate()
{
    if (!_tryGetGimbalControl()) {
        if (_activeGimbal) {
            // Resending would ask the user for control again each time, and move the gimbal once others release it
            _endRates();
        }
        return;
    }

    // We send raw mavlink instead of using MAV_CMD_DO_GIMBAL_MANAGER_PITCHYAW because
    // when both pitch and yaw stop simultaneously, Vehicle's duplicate command detection
    // drops the second sendMavCommand call, leaving one axis spinning indefinitely.
    _sendGimbalAttitudeRates(_activeGimbal, _activeGimbal->pitchRate(), _activeGimbal->yawRate());

    // Stop timeout if both unset.
    if ((_activeGimbal->pitchRate() == 0.f) && (_activeGimbal->yawRate() == 0.f)) {
        _rateSender.cancel();
    } else {
        _rateSender.scheduleRepeating(kRateResend, [this]() { _rateSenderTimeout(); });
    }
}

void GimbalController::sendGimbalRate(float pitch_rate_deg_s, float yaw_rate_deg_s)
{
    if (!_tryGetGimbalControl()) {
        return;
    }

    _sendGimbalAttitudeRates(_activeGimbal, pitch_rate_deg_s, yaw_rate_deg_s);

    if (pitch_rate_deg_s == 0.f && yaw_rate_deg_s == 0.f) {
        _rateSender.cancel();
    } else {
        _rateSender.scheduleRepeating(kRateResend, [this]() { _rateSenderTimeout(); });
    }
}

void GimbalController::_sendGimbalAttitudeRates(Gimbal* gimbal, float pitch_rate_deg_s, float yaw_rate_deg_s)
{
    auto sharedLink = _vehicle->vehicleLinkManager()->primaryLink().lock();
    if (!sharedLink) {
        qCDebug(GimbalControllerLog) << "_sendGimbalAttitudeRates: primary link gone!";
        return;
    }

    uint32_t flags = GIMBAL_MANAGER_FLAGS_ROLL_LOCK | GIMBAL_MANAGER_FLAGS_PITCH_LOCK | GIMBAL_MANAGER_FLAGS_YAW_IN_VEHICLE_FRAME;  // use vehicle/body frame

    // Preserve current yaw-lock state instead of changing it:
    if (gimbal->yawLock()) {
        flags |= GIMBAL_MANAGER_FLAGS_YAW_LOCK;
    }

    // Only the attitude is left out: ArduPilot takes a roll rate of NAN for an internal error, which keeps it from
    // arming.
    const float qnan[4] = {NAN, NAN, NAN, NAN};
    mavlink_message_t msg;

    mavlink_msg_gimbal_manager_set_attitude_pack_chan(
        MAVLinkProtocol::instance()->getSystemId(), MAVLinkProtocol::getComponentId(), sharedLink->mavlinkChannel(), &msg, _vehicle->id(),
        static_cast<uint8_t>(gimbal->managerCompid()->rawValue().toUInt()), flags, static_cast<uint8_t>(gimbal->deviceId()->rawValue().toUInt()), qnan, 0.0f,
        qDegreesToRadians(pitch_rate_deg_s), qDegreesToRadians(yaw_rate_deg_s));

    _vehicle->sendMessageOnLinkThreadSafe(sharedLink.get(), msg);
    if (gimbal == _activeGimbal) {
        _activeGimbalTurning = (pitch_rate_deg_s != 0.0f) || (yaw_rate_deg_s != 0.0f);
    }
}

void GimbalController::_endRates()
{
    _rateSender.cancel();
    _activeGimbal->setPitchRate(0.0f);
    _activeGimbal->setYawRate(0.0f);
    _activeGimbalTurning = false;
}

void GimbalController::_rateSenderTimeout()
{
    // Send rate again to avoid timeout on autopilot side.
    sendRate();
}

void GimbalController::setGimbalYawLock(bool set)
{
    if (!_tryGetGimbalControl()) {
        return;
    }

    // Roll and pitch are usually "locked", so with horizon and not with aircraft.
    uint32_t flags = GIMBAL_DEVICE_FLAGS_ROLL_LOCK | GIMBAL_DEVICE_FLAGS_PITCH_LOCK;
    if (set) {
        flags |= GIMBAL_DEVICE_FLAGS_YAW_LOCK;
    }

    sendPitchYawFlags(flags);
}

void GimbalController::sendPitchYawFlags(uint32_t flags)
{
    const bool yaw_in_vehicle_frame = _yawInVehicleFrame(flags);

    _vehicle->sendMavCommand(_activeGimbal->managerCompid()->rawValue().toUInt(), MAV_CMD_DO_GIMBAL_MANAGER_PITCHYAW, true, _activeGimbal->absolutePitch()->rawValue().toFloat(),
                             yaw_in_vehicle_frame ? _activeGimbal->bodyYaw()->rawValue().toFloat() : _activeGimbal->absoluteYaw()->rawValue().toFloat(), NAN, NAN, flags, 0,
                             _activeGimbal->deviceId()->rawValue().toUInt());
}

void GimbalController::acquireGimbalControl()
{
    if (!_activeGimbal) {
        qCCritical(GimbalControllerLog) << "acquireGimbalControl: active gimbal is nullptr, returning";
        return;
    }

    if (!_gcsSystemIdSupportsGimbalControl()) {
        _showGcsSystemIdUnsupportedMessage();
        return;
    }

    _vehicle->sendMavCommand(
        _activeGimbal->managerCompid()->rawValue().toUInt(), MAV_CMD_DO_GIMBAL_MANAGER_CONFIGURE, true,
        MAVLinkProtocol::instance()->getSystemId(),  // Set us in primary control.
        MAVLinkProtocol::getComponentId(),           // Set us in primary control
        -1.f,                                        // Leave secondary unchanged
        -1.f,                                        // Leave secondary unchanged
        NAN,                                         // Reserved
        NAN,                                         // Reserved
        _activeGimbal->deviceId()->rawValue().toUInt());
}

void GimbalController::releaseGimbalControl()
{
    if (!_activeGimbal) {
        qCCritical(GimbalControllerLog) << "releaseGimbalControl: active gimbal is nullptr, returning";
        return;
    }

    if (_activeGimbalTurning || _rateSender.active()) {
        _stopActiveGimbal();
    }

    _vehicle->sendMavCommand(
        _activeGimbal->managerCompid()->rawValue().toUInt(), MAV_CMD_DO_GIMBAL_MANAGER_CONFIGURE, true,
        -3.f,  // Release primary control if we have control
        -3.f,  // Release primary control if we have control
        -1.f,  // Leave secondary control unchanged
        -1.f,  // Leave secondary control unchanged
        NAN,   // Reserved
        NAN,   // Reserved
        _activeGimbal->deviceId()->rawValue().toUInt());
}
