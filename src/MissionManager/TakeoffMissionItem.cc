#include "TakeoffMissionItem.h"

#include "FirmwarePlugin.h"
#include "MissionCommandTree.h"
#include "MissionSettingsItem.h"
#include "MultiVehicleManager.h"
#include "PlanMasterController.h"
#include "PlanViewSettings.h"
#include "QGroundControlQmlGlobal.h"
#include "SettingsManager.h"
#include "Vehicle.h"

TakeoffMissionItem::TakeoffMissionItem(PlanMasterController* masterController, bool flyView, MissionSettingsItem* settingsItem, bool forLoad)
    : SimpleMissionItem(masterController, flyView, forLoad)
    , _settingsItem(settingsItem)
{
    _init(forLoad);
}

TakeoffMissionItem::TakeoffMissionItem(MAV_CMD takeoffCmd, PlanMasterController* masterController, bool flyView, MissionSettingsItem* settingsItem, bool forLoad)
    : SimpleMissionItem(masterController, flyView, false /* forLoad */)
    , _settingsItem(settingsItem)
{
    setCommand(takeoffCmd);
    _init(forLoad);
}

TakeoffMissionItem::TakeoffMissionItem(const MissionItem& missionItem, PlanMasterController* masterController, bool flyView, MissionSettingsItem* settingsItem, bool forLoad)
    : SimpleMissionItem(masterController, flyView, missionItem)
    , _settingsItem(settingsItem)
{
    _init(forLoad);
}

TakeoffMissionItem::~TakeoffMissionItem() {}

void TakeoffMissionItem::_init(bool forLoad)
{
    _editorQml = QStringLiteral("qrc:/qml/QGroundControl/PlanView/SimpleItemEditor.qml");

    connect(_settingsItem, &MissionSettingsItem::coordinateChanged, this, &TakeoffMissionItem::launchCoordinateChanged);
    connect(_settingsItem, &MissionSettingsItem::homePositionFromVehicleChanged, this, &TakeoffMissionItem::homePositionFromVehicleChanged);
    connect(_settingsItem, &MissionSettingsItem::coordinateChanged, this, &TakeoffMissionItem::_followVehicleHomePosition);
    connect(_settingsItem, &MissionSettingsItem::homePositionFromVehicleChanged, this, &TakeoffMissionItem::_followVehicleHomePosition);

    if (_flyView) {
        _initLaunchTakeoffAtSameLocation();
        return;
    }

    QGeoCoordinate homePosition = _settingsItem->coordinate();
    if (!homePosition.isValid()) {
        Vehicle* activeVehicle = MultiVehicleManager::instance()->activeVehicle();
        if (activeVehicle) {
            homePosition = activeVehicle->homePosition();
            if (homePosition.isValid()) {
                _settingsItem->setCoordinate(homePosition);
            }
        }
    }

    if (forLoad) {
        // Load routines will set the rest up after load
        return;
    }

    _initLaunchTakeoffAtSameLocation();
    if (homePosition.isValid()) {
        if (_launchTakeoffAtSameLocation) {
            SimpleMissionItem::setCoordinate(homePosition);
        } else {
            // Only places a takeoff that has no climb out point yet: one from a vehicle or a file keeps its own
            _setLaunchCoordinate(homePosition);
        }
    }

    // Wizard mode is set if:
    //  - Launch position is missing - requires prompt to user to click to set launch
    //  - Fixed wing - warn about climb out position adjustment
    if (!homePosition.isValid() || _controllerVehicle->fixedWing()) {
        _wizardMode = true;
    }

    setDirty(false);
}

void TakeoffMissionItem::_setLaunchTakeoffAtSameLocation(bool launchTakeoffAtSameLocation)
{
    if (launchTakeoffAtSameLocation != _launchTakeoffAtSameLocation) {
        _launchTakeoffAtSameLocation = launchTakeoffAtSameLocation;
        if (_launchTakeoffAtSameLocation) {
            if (homePositionFromVehicle()) {
                _followVehicleHomePosition();
            } else {
                _setLaunchCoordinate(coordinate());
            }
        }
        emit launchTakeoffAtSameLocationChanged(_launchTakeoffAtSameLocation);
        setDirty(true);
    }
}

QGeoCoordinate TakeoffMissionItem::launchCoordinate(void) const
{
    return _settingsItem->coordinate();
}

bool TakeoffMissionItem::homePositionFromVehicle(void) const
{
    return _settingsItem->homePositionFromVehicle();
}

void TakeoffMissionItem::_followVehicleHomePosition(void)
{
    const QGeoCoordinate homePosition = _settingsItem->coordinate();
    if (_launchTakeoffAtSameLocation && homePositionFromVehicle() && homePosition.isValid() &&
        (coordinate().latitude() != homePosition.latitude() || coordinate().longitude() != homePosition.longitude())) {
        SimpleMissionItem::setCoordinate(homePosition);
    }
}

void TakeoffMissionItem::setCoordinate(const QGeoCoordinate& coordinate)
{
    if (_launchTakeoffAtSameLocation && homePositionFromVehicle()) {
        return;
    }

    if (coordinate != this->coordinate()) {
        SimpleMissionItem::setCoordinate(coordinate);
        if (_launchTakeoffAtSameLocation) {
            _settingsItem->setCoordinate(coordinate);
        }
    }
}

bool TakeoffMissionItem::isTakeoffCommand(MAV_CMD command)
{
    return MissionCommandTree::instance()->isTakeoffCommand(command);
}

bool TakeoffMissionItem::isVTOLMulticopterTakeoff(Vehicle* vehicle, MAV_CMD command)
{
    // clang-format off
    return vehicle &&
           command == MAV_CMD_NAV_TAKEOFF &&
           vehicle->firmwarePlugin()->isCapable(vehicle, FirmwarePlugin::VTOLMulticopterTakeoffCapability);
    // clang-format on
}

QString TakeoffMissionItem::commandDescription(void) const
{
    return isVTOLMulticopterTakeoff(_controllerVehicle, mavCommand())
        ? tr("Take off vertically and continue the mission in multicopter mode.")
        : SimpleMissionItem::commandDescription();
}

QString TakeoffMissionItem::commandName(void) const
{
    return isVTOLMulticopterTakeoff(_controllerVehicle, mavCommand()) ? tr("Multicopter takeoff") : SimpleMissionItem::commandName();
}

void TakeoffMissionItem::_initLaunchTakeoffAtSameLocation(void)
{
    if (specifiesCoordinate()) {
        if (_controllerVehicle->fixedWing() || (_controllerVehicle->vtol() && !isVTOLMulticopterTakeoff(_controllerVehicle, mavCommand()))) {
            _setLaunchTakeoffAtSameLocation(false);
        } else {
            // PX4 specifies a coordinate for takeoff even for multi-rotor. But it makes more sense to not have a coordinate
            // from and end user standpoint. So even for PX4 we try to keep launch and takeoff at the same position. Unless the
            // user has moved/loaded launch at a different location than takeoff.
            if (coordinate().isValid() && _settingsItem->coordinate().isValid()) {
                _setLaunchTakeoffAtSameLocation(
                    coordinate().latitude() == _settingsItem->coordinate().latitude() && coordinate().longitude() == _settingsItem->coordinate().longitude());
            } else {
                _setLaunchTakeoffAtSameLocation(true);
            }
        }
    } else {
        _setLaunchTakeoffAtSameLocation(true);
    }
}

bool TakeoffMissionItem::load(QTextStream& loadStream)
{
    bool success = SimpleMissionItem::load(loadStream);
    if (success) {
        _initLaunchTakeoffAtSameLocation();
    }
    _wizardMode = false;  // Always be off for loaded items
    return success;
}

bool TakeoffMissionItem::load(const QJsonObject& json, int sequenceNumber, QString& errorString)
{
    bool success = SimpleMissionItem::load(json, sequenceNumber, errorString);
    if (success) {
        _initLaunchTakeoffAtSameLocation();
    }
    _wizardMode = false;  // Always be off for loaded items
    return success;
}

void TakeoffMissionItem::_setLaunchCoordinate(const QGeoCoordinate& launchCoordinate)
{
    if (!launchCoordinate.isValid()) {
        return;
    }

    if (!homePositionFromVehicle()) {
        _settingsItem->setCoordinate(launchCoordinate);
    }

    if (!coordinate().isValid()) {
        SimpleMissionItem::setCoordinate(_defaultTakeoffCoordinate(_settingsItem->coordinate()));
    }
}

void TakeoffMissionItem::placeAtDefaultPosition()
{
    const QGeoCoordinate launchCoordinate = this->launchCoordinate();
    if (launchCoordinate.isValid()) {
        SimpleMissionItem::setCoordinate(_defaultTakeoffCoordinate(launchCoordinate));
    }
}

QGeoCoordinate TakeoffMissionItem::_defaultTakeoffCoordinate(const QGeoCoordinate& launchCoordinate)
{
    if (_launchTakeoffAtSameLocation) {
        return launchCoordinate;
    }

    // Default distance is VTOL transition to takeoff point distance
    double distance = SettingsManager::instance()->planViewSettings()->vtolTransitionDistance()->rawValue().toDouble();
    if (_controllerVehicle->fixedWing()) {
        double altitude = this->altitude()->rawValue().toDouble();

        if (altitudeFrame() == QGroundControlQmlGlobal::AltitudeFrameRelative) {
            // Offset for fixed wing climb out of 30 degrees to specified altitude
            if (altitude > 0.0) {
                distance = altitude / tan(qDegreesToRadians(30.0));
            }
        } else {
            // An AMSL altitude includes the height of the launch position, which is no part of the climb
            if ((altitudeFrame() == QGroundControlQmlGlobal::AltitudeFrameAbsolute) && !qIsNaN(launchCoordinate.altitude())) {
                altitude -= launchCoordinate.altitude();
            }
            // Without a climb the point would be on or behind the launch position
            if (altitude > 0.0) {
                distance = altitude * 1.5;
            }
        }
    }
    return launchCoordinate.atDistanceAndAzimuth(distance, 0);
}
