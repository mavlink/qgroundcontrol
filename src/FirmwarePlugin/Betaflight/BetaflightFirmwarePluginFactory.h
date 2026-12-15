#pragma once

#include "FirmwarePluginFactory.h"
#include "QGCMAVLink.h"

class BetaflightFirmwarePlugin;

class BetaflightFirmwarePluginFactory : public FirmwarePluginFactory
{
    Q_OBJECT

public:
    BetaflightFirmwarePluginFactory();

    QList<QGCMAVLink::FirmwareClass_t> supportedFirmwareClasses() const final;
    QList<QGCMAVLink::VehicleClass_t> supportedVehicleClasses() const final;
    FirmwarePlugin* firmwarePluginForAutopilot(MAV_AUTOPILOT autopilotType, MAV_TYPE vehicleType) final;

private:
    BetaflightFirmwarePlugin* _pluginInstance = nullptr;
};
