#include <QtCore/QTextStream>

#include "MultiVehicleManager.h"
#include "ParameterManager.h"
#include "QGCMAVLink.h"
#include "QmlObjectListModel.h"
#include "Vehicle.h"

namespace {

void writeVehicleInfo(QTextStream& stream, const Vehicle& vehicle)
{
    stream << "# Stack: " << QGCMAVLink::firmwareClassToCanonicalString(QGCMAVLink::firmwareClass(vehicle.firmwareType())) << "\n";
    stream << "# Vehicle: " << QGCMAVLink::vehicleClassToCanonicalString(QGCMAVLink::vehicleClass(vehicle.vehicleType())) << "\n";
    stream << "# Version: " << vehicle.firmwareMajorVersion() << "." << vehicle.firmwareMinorVersion() << "." << vehicle.firmwarePatchVersion() << " "
           << vehicle.firmwareVersionTypeString() << "\n";
    stream << "# Git Revision: " << vehicle.gitHash() << "\n";
}

}  // namespace

ParameterManager::ParameterManager(Vehicle& vehicle)
    : ParameterManager(
          vehicle.stateContext(),
          Services{
              .transport = vehicle,
              .components = *vehicle.compInfoManager(),
              .ftp = vehicle.ftpManager(),
              .offlineFile = vehicle.isOfflineEditingVehicle() ? std::make_optional(vehicle.offlineEditingParamFile()) : std::nullopt,
              .defaultComponentId = [&vehicle]() { return vehicle.defaultComponentId(); },
              .setOfflineComponentId = [&vehicle](int componentId) { vehicle.setOfflineEditingDefaultComponentId(componentId); },
              .remapName = [&vehicle](const QString& name) { return vehicle.remapParamName(name); },
              .genericFirmware = [&vehicle]() { return vehicle.genericFirmware(); },
              .multipleVehicles = []() { return MultiVehicleManager::instance()->vehicles()->count() > 1; },
              .setRebootRequired = [&vehicle]() { vehicle.setRebootRequired(); },
              .readyPreChecks = [&vehicle]() { vehicle.parametersReadyPreChecks(); },
              .writeVehicleInfo = [&vehicle](QTextStream& stream) { writeVehicleInfo(stream, vehicle); },
          })
{}
