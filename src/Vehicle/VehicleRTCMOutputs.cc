#include "VehicleRTCMOutputs.h"

#include <utility>

#include <QtCore/QHash>

#include "GPSCorrectionSettings.h"
#include "MAVLinkEnums.h"
#include "MultiVehicleManager.h"
#include "QmlObjectListModel.h"
#include "RTCMMAVLink.h"
#include "Vehicle.h"
#include "VehicleGPSFactGroup.h"
#include "VehicleLinkManager.h"

namespace {

QList<RTCMMAVLink::Output> correctionOutputs(GPSCorrectionSettings::CorrectionVehicles selection)
{
    QHash<const LinkInterface*, qsizetype> links;
    QList<RTCMMAVLink::Output> outputs;
    auto* manager = MultiVehicleManager::instance();
    if (!manager) {
        return {};
    }
    // Only a vehicle still on the live list can own an output, even during an active vehicle change.
    const Vehicle* const active = manager->activeVehicle();
    auto* vehicles = manager->vehicles();
    for (int index = 0; index < vehicles->count(); ++index) {
        auto* vehicle = vehicles->value<Vehicle*>(index);
        if (!vehicle || !vehicle->vehicleLinkManager() || (selection == GPSCorrectionSettings::ActiveVehicle && vehicle != active)) {
            continue;
        }
        const auto link = vehicle->vehicleLinkManager()->primaryLink().lock();
        qsizetype destination = links.value(link.get(), -1);
        if (destination < 0) {
            auto output = RTCMMAVLink::outputForLink(link);
            if (!output) {
                continue;
            }
            destination = outputs.size();
            links.insert(link.get(), destination);
            outputs.append(std::move(*output));
        }
        auto* gps = vehicle->gpsFactGroup();
        const int fix = gps && gps->telemetryAvailable() ? gps->lock()->rawValue().toInt() : GPS_FIX_TYPE_NO_GPS;
        outputs[destination].vehicles.append({.id = static_cast<int>(vehicle->id()), .rtkFix = fix == GPS_FIX_TYPE_RTK_FLOAT || fix == GPS_FIX_TYPE_RTK_FIXED});
    }
    return outputs;
}

bool activeLinkShared()
{
    auto* manager = MultiVehicleManager::instance();
    auto* active = manager ? manager->activeVehicle() : nullptr;
    if (!active || !manager->vehicles()->contains(active) || !active->vehicleLinkManager()) {
        return false;
    }
    const auto link = active->vehicleLinkManager()->primaryLink().lock();
    if (!RTCMMAVLink::acceptsCorrections(link)) {
        return false;
    }
    // A vehicle can hear the broadcast even when it uses this link only as a backup.
    auto* vehicles = manager->vehicles();
    for (int index = 0; index < vehicles->count(); ++index) {
        auto* other = vehicles->value<Vehicle*>(index);
        if (other && other != active && other->vehicleLinkManager() && other->vehicleLinkManager()->containsLink(link.get())) {
            return true;
        }
    }
    return false;
}

}  // namespace

void VehicleRTCMOutputs::bind(RTCMMAVLink* sender)
{
    if (sender) {
        sender->setOutputProvider([sender]() { return correctionOutputs(sender->vehicles()); }, activeLinkShared);
    }
}
