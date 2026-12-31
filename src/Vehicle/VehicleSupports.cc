#include "VehicleSupports.h"

#include "FirmwareFeatures.h"
#include "Vehicle.h"

VehicleSupports::VehicleSupports(Vehicle* vehicle)
    : QObject(vehicle)
    , _vehicle(vehicle)
{
    connect(_vehicle, &Vehicle::firmwareTypeChanged, this, &VehicleSupports::terrainFrameChanged);
    connect(_vehicle, &Vehicle::firmwareTypeChanged, this, &VehicleSupports::vtolMulticopterTakeoffChanged);
    connect(_vehicle, &Vehicle::vehicleTypeChanged, this, &VehicleSupports::vtolMulticopterTakeoffChanged);
}

bool VehicleSupports::throttleModeCenterZero() const
{
    return _vehicle->firmwareFeatures().supportsThrottleModeCenterZero();
}

bool VehicleSupports::negativeThrust() const
{
    return _vehicle->firmwareFeatures().supportsNegativeThrust(_vehicle);
}

bool VehicleSupports::jsButton() const
{
    return _vehicle->firmwareFeatures().supportsJSButton();
}

bool VehicleSupports::radio() const
{
    return _vehicle->firmwareFeatures().supportsRadio();
}

bool VehicleSupports::motorInterference() const
{
    return _vehicle->firmwareFeatures().supportsMotorInterference();
}

bool VehicleSupports::smartRTL() const
{
    return _vehicle->firmwareFeatures().supportsSmartRTL();
}

bool VehicleSupports::terrainFrame() const
{
    return !_vehicle->px4Firmware();
}

bool VehicleSupports::guidedMode() const
{
    return _vehicle->firmwareFeatures().isCapable(_vehicle, FirmwareFeatures::GuidedModeCapability);
}

bool VehicleSupports::pauseVehicle() const
{
    return _vehicle->firmwareFeatures().isCapable(_vehicle, FirmwareFeatures::PauseVehicleCapability);
}

bool VehicleSupports::orbitMode() const
{
    return _vehicle->firmwareFeatures().isCapable(_vehicle, FirmwareFeatures::OrbitModeCapability);
}

bool VehicleSupports::roiMode() const
{
    return _vehicle->firmwareFeatures().isCapable(_vehicle, FirmwareFeatures::ROIModeCapability);
}

bool VehicleSupports::setHomeMissionCommand() const
{
    return _vehicle && _vehicle->firmwareFeatures().supportedMissionCommands(_vehicle->vehicleClass()).contains(MAV_CMD_DO_SET_HOME);
}

bool VehicleSupports::takeoffMissionCommand() const
{
    return _vehicle->firmwareFeatures().isCapable(_vehicle, FirmwareFeatures::TakeoffVehicleCapability);
}

bool VehicleSupports::guidedTakeoffWithAltitude() const
{
    return _vehicle->firmwareFeatures().isCapable(_vehicle, FirmwareFeatures::GuidedTakeoffCapability);
}

bool VehicleSupports::guidedTakeoffWithoutAltitude() const
{
    return takeoffMissionCommand() && !guidedTakeoffWithAltitude();
}

bool VehicleSupports::changeHeading() const
{
    return _vehicle->firmwareFeatures().isCapable(_vehicle, FirmwareFeatures::ChangeHeadingCapability);
}

bool VehicleSupports::vtolMulticopterTakeoff() const
{
    return _vehicle->firmwareFeatures().isCapable(_vehicle, FirmwareFeatures::VTOLMulticopterTakeoffCapability);
}
