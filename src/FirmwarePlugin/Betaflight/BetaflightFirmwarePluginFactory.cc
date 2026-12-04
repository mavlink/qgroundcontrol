#include "BetaflightFirmwarePluginFactory.h"

#include "BetaflightFirmwarePlugin.h"

BetaflightFirmwarePluginFactory BetaflightFirmwarePluginFactory;

BetaflightFirmwarePluginFactory::BetaflightFirmwarePluginFactory() {}

QList<QGCMAVLink::FirmwareClass_t> BetaflightFirmwarePluginFactory::supportedFirmwareClasses() const
{
    return {QGCMAVLink::FirmwareClassBetaflight};
}

QList<QGCMAVLink::VehicleClass_t> BetaflightFirmwarePluginFactory::supportedVehicleClasses() const
{
    return {QGCMAVLink::VehicleClassMultiRotor, QGCMAVLink::VehicleClassFixedWing};
}

FirmwarePlugin* BetaflightFirmwarePluginFactory::firmwarePluginForAutopilot(MAV_AUTOPILOT autopilotType,
                                                                            MAV_TYPE /*vehicleType*/)
{
    if (autopilotType != MAV_AUTOPILOT_BETAFLIGHT) {
        return nullptr;
    }
    if (!_pluginInstance) {
        _pluginInstance = new BetaflightFirmwarePlugin();
    }
    return _pluginInstance;
}
