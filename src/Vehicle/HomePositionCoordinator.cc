#include "HomePositionCoordinator.h"

#include <utility>

#include "AppMessages.h"
#include "Fact.h"
#include "FirmwarePlugin.h"
#include "FlyViewSettings.h"
#include "PositionManager.h"
#include "SettingsManager.h"
#include "TerrainQueryCoordinator.h"
#include "Vehicle.h"

HomePositionCoordinator::HomePositionCoordinator(Vehicle& vehicle, TerrainQueryCoordinator& terrain, PositionManager* positions)
    : QObject(&vehicle)
    , _vehicle(vehicle)
    , _terrain(terrain)
    , _positions(positions)
{
    connect(&_terrain, &TerrainQueryCoordinator::homeAltitudeReady, this, [this](const QGeoCoordinate& coord, double altitudeAMSL) {
        _pendingManualHome = coord;
        _pendingManualHome.setAltitude(altitudeAMSL);
        _sendPendingManualHome();
    });
    connect(&_vehicle, &Vehicle::mavCommandResult, this, &HomePositionCoordinator::_commandResult);

    if (!positions) {
        return;
    }
    _automaticUpdates = SettingsManager::instance()->flyViewSettings()->updateHomePosition();
    connect(_automaticUpdates, &Fact::rawValueChanged, this, [this] { _update = {}; });
    connect(positions, &PositionManager::gcsPositionChanged, this, &HomePositionCoordinator::_updateFromGcs);
    // A stationary GCS can already have a fix when the vehicle first reports its position.
    connect(&_vehicle, &Vehicle::coordinateChanged, this, &HomePositionCoordinator::_updateFromGcs, Qt::SingleShotConnection);
    connect(&_vehicle, &Vehicle::capabilitiesKnownChanged, this, &HomePositionCoordinator::_resumeUpdate);
    connect(&_vehicle, &Vehicle::initialConnectComplete, this, &HomePositionCoordinator::_resumeUpdate);
    connect(&_vehicle, &Vehicle::homePositionChanged, this, &HomePositionCoordinator::_resumeUpdate);
}

void HomePositionCoordinator::setHome(const QGeoCoordinate& coord)
{
    if (!coord.isValid()) {
        return;
    }
    _update = {};
    _pendingManualHome = {};
    _terrain.requestHomeAltitude(coord);
}

void HomePositionCoordinator::_sendPendingManualHome()
{
    // Terrain can resolve before the previous command finishes. The queue rejects a second DO_SET_HOME.
    if (_vehicle.isMavCommandPending(_vehicle.defaultComponentId(), MAV_CMD_DO_SET_HOME)) {
        return;
    }
    const auto home = std::exchange(_pendingManualHome, {});
    _sendHome(home, static_cast<float>(home.altitude()), true);
}

void HomePositionCoordinator::_updateFromGcs()
{
    if (!_positions || !_automaticUpdates || !_automaticUpdates->rawValue().toBool() || !_vehicle.coordinate().isValid() ||
        !_vehicle.firmwarePlugin()->supportedMissionCommands(_vehicle.vehicleClass()).contains(MAV_CMD_DO_SET_HOME)) {
        _update = {};
        return;
    }
    if (_terrain.homeAltitudePending() || _pendingManualHome.isValid() || _vehicle.isMavCommandPending(_vehicle.defaultComponentId(), MAV_CMD_DO_SET_HOME)) {
        return;
    }
    const auto observation = _positions->acceptedObservation();
    if (!observation) {
        _update = {};
        return;
    }
    // Unknown capabilities do not imply COMMAND_LONG. Some links skip negotiation entirely.
    if (!_vehicle.capabilitiesKnown() && !_vehicle.isInitialConnectComplete()) {
        _update = {.wait = Wait::Capabilities};
        return;
    }
    // Without a GCS height above mean sea level, move home horizontally only.
    const double homeAltitude = _vehicle.homePosition().altitude();
    const float altitude = static_cast<float>(observation->altitudeMslMeters().value_or(homeAltitude));
    if (!qIsFinite(altitude)) {
        _update = {.wait = Wait::Home};
        return;
    }
    const QGeoCoordinate gcsPosition = observation->position.coordinate();
    _update = {.sentPosition = gcsPosition, .sentBeforeHome = !qIsFinite(homeAltitude)};
    _sendHome(gcsPosition, altitude, false);
}

void HomePositionCoordinator::_resumeUpdate()
{
    if (_update.wait == Wait::Capabilities || (_update.wait == Wait::Home && qIsFinite(_vehicle.homePosition().altitude()))) {
        // Consume the request before sending: the command itself can produce another HOME_POSITION.
        _update = {};
        _updateFromGcs();
    }
}

void HomePositionCoordinator::_commandResult(quint32, int componentId, int command, int result, int failureCode)
{
    if (command != MAV_CMD_DO_SET_HOME || componentId != _vehicle.defaultComponentId() || failureCode == Vehicle::MavCmdResultFailureDuplicateCommand) {
        return;
    }
    // A late ACK for the timed-out command could be mistaken for the next DO_SET_HOME.
    if (failureCode == Vehicle::MavCmdResultFailureNoResponseToCommand) {
        _update = {};
        if (_pendingManualHome.isValid() || _terrain.homeAltitudePending()) {
            _pendingManualHome = {};
            _terrain.cancelHomeAltitude();
            QGC::showAppMessage(tr("Set Home not sent: the previous home command timed out. Check the vehicle's home position before trying again."));
        }
        return;
    }
    if (_pendingManualHome.isValid()) {
        _sendPendingManualHome();
        return;
    }
    if (!_update.sentPosition.isValid() || failureCode != Vehicle::MavCmdResultCommandResultOnly) {
        return;
    }
    const auto completed = std::exchange(_update, {});
    // Movement can stop before the ACK. Compare with the sent fix but only send a fresh observation.
    if (result == MAV_RESULT_ACCEPTED && _positions && _positions->gcsPosition() != completed.sentPosition) {
        _updateFromGcs();
    }
    // The estimator may not have an origin yet. Home and ACK can arrive in either order.
    if (completed.sentBeforeHome && (result == MAV_RESULT_FAILED || result == MAV_RESULT_TEMPORARILY_REJECTED)) {
        _update.wait = Wait::Home;
        _resumeUpdate();
    }
}

void HomePositionCoordinator::_sendHome(const QGeoCoordinate& coord, float altitudeAMSL, bool showError)
{
    // Zero requests a north heading. Leave yaw unspecified for both command formats.
    const float noYaw = static_cast<float>(qQNaN());
    const int componentId = _vehicle.defaultComponentId();
    if (_vehicle.capabilityBits() & MAV_PROTOCOL_CAPABILITY_COMMAND_INT) {
        _vehicle.sendMavCommandInt(componentId, MAV_CMD_DO_SET_HOME, MAV_FRAME_GLOBAL, showError, 0, 0, 0, noYaw, coord.latitude(), coord.longitude(), altitudeAMSL);
    } else {
        _vehicle.sendMavCommand(
            componentId, MAV_CMD_DO_SET_HOME, showError, 0, 0, 0, noYaw, static_cast<float>(coord.latitude()), static_cast<float>(coord.longitude()), altitudeAMSL);
    }
}
