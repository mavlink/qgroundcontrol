#include "GPSVehicleBindings.h"

#include "GPSCorrectionManager.h"
#include "LinkConfiguration.h"
#include "MultiVehicleManager.h"
#include "RTCMMAVLink.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"
#include "VehicleRTCMOutputs.h"

void GPSVehicleBindings::bindCorrections(GPSCorrectionManager* corrections)
{
    if (corrections) {
        VehicleRTCMOutputs::bind(corrections->rtcmMavlink());
        bindActiveLink(corrections);
    }
}

void GPSVehicleBindings::bindActiveLink(GPSCorrectionManager* corrections)
{
    if (!corrections || corrections->findChild<GPSVehicleBindings*>(Qt::FindDirectChildrenOnly)) {
        return;
    }
    if (auto* const vehicles = MultiVehicleManager::instance()) {
        auto* const binding = new GPSVehicleBindings(corrections);
        connect(vehicles, &MultiVehicleManager::activeVehicleChanged, binding, &GPSVehicleBindings::_followActiveVehicle);
        binding->_followActiveVehicle(vehicles->activeVehicle());
    }
}

GPSVehicleBindings::GPSVehicleBindings(GPSCorrectionManager* corrections)
    : QObject(corrections)
    , _corrections(corrections)
{}

void GPSVehicleBindings::_followActiveVehicle(Vehicle* vehicle)
{
    disconnect(_primaryLinkConnection);
    const auto* const links = vehicle ? vehicle->vehicleLinkManager() : nullptr;
    if (links) {
        _primaryLinkConnection = connect(links, &VehicleLinkManager::primaryLinkChanged, this, [this, links]() { _followActiveLink(links->primaryLinkConfiguration()); });
    }
    _followActiveLink(links ? links->primaryLinkConfiguration() : nullptr);
}

void GPSVehicleBindings::_followActiveLink(const LinkConfiguration* config)
{
    disconnect(_linkLatencyConnection);
    if (config) {
        _linkLatencyConnection = connect(config, &LinkConfiguration::highLatencyChanged, this, [this, config]() { _updateActiveLink(config); });
    }
    _updateActiveLink(config);
}

void GPSVehicleBindings::_updateActiveLink(const LinkConfiguration* config)
{
    using ActiveLink = GPSCorrectionManager::ActiveLink;
    if (config && config->isHighLatency()) {
        _corrections->setActiveLink(ActiveLink::HighLatency);
    } else {
        _corrections->setActiveLink(RTCMMAVLink::acceptsCorrections(config) ? ActiveLink::Eligible : ActiveLink::Unavailable);
    }
}
