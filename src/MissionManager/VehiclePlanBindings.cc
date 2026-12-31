#include "VehiclePlanBindings.h"

#include "GeoFenceManager.h"
#include "MissionManager.h"
#include "RallyPointManager.h"
#include "TrajectoryPoints.h"
#include "Vehicle.h"

namespace {

template <typename Manager, typename Signal>
AsyncFunctionState::SetupFunction planRequest(Manager* manager, Signal complete)
{
    return [manager, complete](AsyncFunctionState* state) {
        state->connectWhileWaiting(manager, &Manager::progressPctChanged, [state](double progress) { state->machine()->setSubProgress(static_cast<float>(progress)); });
        state->connectToCompletion(manager, complete);
        manager->loadFromVehicle();
    };
}

}  // namespace

InitialConnectStateMachine::PlanRequests VehiclePlanBindings::bind(Vehicle& vehicle, bool startsInitialConnect)
{
    auto* const mission = new MissionManager(&vehicle);
    auto* const fence = new GeoFenceManager(&vehicle);
    auto* const rally = new RallyPointManager(&vehicle);
    vehicle._missionManager = mission;
    vehicle._geoFenceManager = fence;
    vehicle._rallyPointManager = rally;

    QObject::connect(mission, &MissionManager::error, &vehicle, &Vehicle::_missionManagerError);
    QObject::connect(fence, &GeoFenceManager::error, &vehicle, &Vehicle::_geoFenceManagerError);
    QObject::connect(rally, &RallyPointManager::error, &vehicle, &Vehicle::_rallyPointManagerError);

    QObject::connect(mission, &MissionManager::newMissionItemsAvailable, &vehicle, &Vehicle::_clearCameraTriggerPoints);
    QObject::connect(mission, &MissionManager::sendComplete, &vehicle, &Vehicle::_clearCameraTriggerPoints);
    QObject::connect(mission, &MissionManager::sendComplete, vehicle._trajectoryPoints, &TrajectoryPoints::clear);
    QObject::connect(mission, &MissionManager::newMissionItemsAvailable, vehicle._trajectoryPoints, &TrajectoryPoints::clear);
    QObject::connect(mission, &MissionManager::currentIndexChanged, &vehicle, [mission, &vehicle](int index) {
        const MissionItem* const item = mission->missionItems().value(index);
        vehicle._updateMissionItem(index, item ? item->coordinate() : QGeoCoordinate{});
    });

    if (!startsInitialConnect) {
        // Offline vehicles and manual links have no startup sequence to finish the plan load.
        QObject::connect(rally, &RallyPointManager::loadComplete, &vehicle, &Vehicle::forceInitialPlanRequestComplete, Qt::SingleShotConnection);
    }

    return {
        .mission = planRequest(mission, &MissionManager::newMissionItemsAvailable),
        .geoFence = planRequest(fence, &GeoFenceManager::loadComplete),
        .rallyPoints = planRequest(rally, &RallyPointManager::loadComplete),
        .geoFenceSupported = [fence]() { return fence->supported(); },
        .rallyPointsSupported = [rally]() { return rally->supported(); },
    };
}
