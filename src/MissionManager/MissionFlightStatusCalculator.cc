#include "MissionFlightStatusCalculator.h"

#include <cmath>

#include <QtMath>

#include "AppSettings.h"
#include "ComplexMissionItem.h"
#include "FirmwarePlugin.h"
#include "FlightPathSegment.h"
#include "LandingComplexItem.h"
#include "MissionSettingsItem.h"
#include "PlanViewSettings.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"
#include "TakeoffMissionItem.h"
#include "Vehicle.h"
#include "VisualMissionItem.h"

void MissionFlightStatusCalculator::reset(Vehicle* controllerVehicle, Vehicle* managerVehicle, bool missionStartsInVTOLMulticopterMode)
{
    _status.totalDistance = 0.0;
    _status.plannedDistance = 0.0;
    _status.maxTelemetryDistance = 0.0;
    _status.minGradient = qQNaN();
    _status.maxGradient = qQNaN();
    _gradientRangeKnown = true;
    _status.totalTime = 0.0;
    _status.hoverTime = 0.0;
    _status.cruiseTime = 0.0;
    _status.hoverDistance = 0.0;
    _status.cruiseDistance = 0.0;
    _status.cruiseSpeed = controllerVehicle->defaultCruiseSpeed();
    _status.hoverSpeed = controllerVehicle->defaultHoverSpeed();
    _status.vehicleSpeed = controllerVehicle->multiRotor() || managerVehicle->vtol() ? _status.hoverSpeed : _status.cruiseSpeed;
    _status.vehicleYaw = qQNaN();
    _status.gimbalYaw = qQNaN();
    _status.gimbalPitch = qQNaN();
    _status.mAhBattery = 0;
    _status.hoverAmps = 0;
    _status.cruiseAmps = 0;
    _status.ampMinutesAvailable = 0;
    _status.hoverAmpsTotal = 0;
    _status.cruiseAmpsTotal = 0;
    _status.batteryChangePoint = -1;
    _status.batteriesRequired = -1;
    _status.vtolMode = missionStartsInVTOLMulticopterMode ? QGCMAVLink::VehicleClassMultiRotor : QGCMAVLink::VehicleClassFixedWing;

    controllerVehicle->firmwarePlugin()->batteryConsumptionData(controllerVehicle, _status.mAhBattery, _status.hoverAmps, _status.cruiseAmps);
    if (_status.mAhBattery != 0) {
        double batteryPercentRemainingAnnounce = SettingsManager::instance()->appSettings()->batteryPercentRemainingAnnounce()->rawValue().toDouble();
        _status.ampMinutesAvailable = static_cast<double>(_status.mAhBattery) / 1000.0 * 60.0 * ((100.0 - batteryPercentRemainingAnnounce) / 100.0);
    }
}

void MissionFlightStatusCalculator::recalc(QmlObjectListModel* visualItems, MissionSettingsItem* settingsItem, Vehicle* controllerVehicle, Vehicle* managerVehicle,
                                           AppSettings* appSettings, PlanViewSettings* planViewSettings, bool missionStartsInVTOLMulticopterMode)
{
    bool firstCoordinateItem = true;
    VisualMissionItem* lastFlyThroughVI = qobject_cast<VisualMissionItem*>(visualItems->get(0));

    bool homePositionValid = settingsItem->coordinate().isValid();

    // If home position is valid we can calculate distances between all waypoints.
    // If home position is not valid we can only calculate distances between waypoints which are
    // both relative altitude.

    // No values for first item
    lastFlyThroughVI->setAltDifference(0);
    lastFlyThroughVI->setAzimuth(0);
    lastFlyThroughVI->setDistance(0);
    lastFlyThroughVI->setDistanceFromStart(0);

    reset(controllerVehicle, managerVehicle, missionStartsInVTOLMulticopterMode);

    bool linkStartToHome = false;
    bool foundRTL = false;
    bool pastLandCommand = false;
    const VisualMissionItem* noCoordinateTakeoffItem = nullptr;  // ArduPilot
    VisualMissionItem* lastNavTargetVI = lastFlyThroughVI;       // As lastFlyThroughVI, without condition gates
    double totalHorizontalDistance = 0;

    for (int i = 0; i < visualItems->count(); i++) {
        VisualMissionItem* item = qobject_cast<VisualMissionItem*>(visualItems->get(i));
        SimpleMissionItem* simpleItem = qobject_cast<SimpleMissionItem*>(item);
        ComplexMissionItem* complexItem = qobject_cast<ComplexMissionItem*>(item);

        if (simpleItem && simpleItem->mavCommand() == MAV_CMD_NAV_RETURN_TO_LAUNCH) {
            foundRTL = true;
        }

        double timeFromStart = qQNaN();

        // Assume the worst
        item->setAzimuth(0);
        item->setDistance(0);
        item->setDistanceFromStart(0);

        // Gimbal states reflect the state AFTER executing the item

        // ROI commands cancel out previous gimbal yaw/pitch
        if (simpleItem) {
            switch (simpleItem->command()) {
            case MAV_CMD_NAV_ROI:
            case MAV_CMD_DO_SET_ROI_LOCATION:
            case MAV_CMD_DO_SET_ROI_WPNEXT_OFFSET:
            case MAV_CMD_DO_GIMBAL_MANAGER_PITCHYAW:
                _status.gimbalYaw = qQNaN();
                _status.gimbalPitch = qQNaN();
                break;
            default:
                break;
            }
        }

        // Look for specific gimbal changes
        double gimbalYaw = item->specifiedGimbalYaw();
        if (!qIsNaN(gimbalYaw) || planViewSettings->showGimbalOnlyWhenSet()->rawValue().toBool()) {
            _status.gimbalYaw = gimbalYaw;
        }
        double gimbalPitch = item->specifiedGimbalPitch();
        if (!qIsNaN(gimbalPitch) || planViewSettings->showGimbalOnlyWhenSet()->rawValue().toBool()) {
            _status.gimbalPitch = gimbalPitch;
        }

        // We don't need to do any more processing if:
        //  Mission Settings Item
        //  We are after an RTL command
        if (i != 0 && !foundRTL) {
            // We must set the mission flight status prior to querying for any values from the item. This is because things like
            // current speed, gimbal, vtol state  impact the values.
            item->setMissionFlightStatus(_status);

            // Link back to home if first item is takeoff and we have home position
            if (firstCoordinateItem && simpleItem && (simpleItem->mavCommand() == MAV_CMD_NAV_TAKEOFF || simpleItem->mavCommand() == MAV_CMD_NAV_VTOL_TAKEOFF)) {
                if (homePositionValid) {
                    linkStartToHome = true;
                    if (controllerVehicle->multiRotor() || controllerVehicle->vtol()) {
                        // We have to special case takeoff, assuming vehicle takes off straight up to specified altitude
                        double azimuth, distance, altDifference;
                        calcPrevWaypointValues(settingsItem, simpleItem, &azimuth, &distance, &altDifference);
                        double takeoffTime = qAbs(altDifference) / appSettings->offlineEditingAscentSpeed()->rawValue().toDouble();
                        _addHoverTime(takeoffTime, 0, -1);
                    }
                    if (!simpleItem->specifiesCoordinate()) {
                        noCoordinateTakeoffItem = simpleItem;
                    }
                }
            }

            if (!pastLandCommand) {
                _addTimeDistance(controllerVehicle, _status.vtolMode == QGCMAVLink::VehicleClassMultiRotor, 0, 0, item->additionalTimeDelay(), 0, -1);
            }

            // The climb or descent continues on course for an unknown distance before the next leg starts
            if (simpleItem && simpleItem->mavCommand() == MAV_CMD_NAV_CONTINUE_AND_CHANGE_ALT && !pastLandCommand && _inForwardFlight(controllerVehicle)) {
                _setGradientRangeUnknown();
            }

            if (item->specifiesCoordinate()) {
                if (!item->isStandaloneCoordinate()) {
                    firstCoordinateItem = false;
                    // The vehicle passes a gate on its way to the next waypoint, whatever the altitude of the gate
                    const bool isGate = simpleItem && simpleItem->mavCommand() == MAV_CMD_CONDITION_GATE;

                    // Update vehicle yaw assuming direction to next waypoint and/or mission item change
                    if (simpleItem) {
                        double newVehicleYaw = simpleItem->specifiedVehicleYaw();
                        if (qIsNaN(newVehicleYaw)) {
                            // No specific vehicle yaw set. Current vehicle yaw is determined from flight path segment direction.
                            if (simpleItem != lastFlyThroughVI) {
                                _status.vehicleYaw = calcArrivalAzimuth(simpleItem, lastFlyThroughVI);
                            }
                        } else {
                            _status.vehicleYaw = newVehicleYaw;
                        }
                        simpleItem->setMissionVehicleYaw(_status.vehicleYaw);
                    }

                    if (lastFlyThroughVI != settingsItem || linkStartToHome) {
                        // This is a subsequent waypoint or we are forcing the first waypoint back to home
                        double azimuth, distance, altDifference;

                        calcPrevWaypointValues(item, lastFlyThroughVI, &azimuth, &distance, &altDifference);

                        // If the last waypoint was a land command, there's a discontinuity at this point
                        if (!lastFlyThroughVI->isLandCommand()) {
                            totalHorizontalDistance += distance;
                            item->setDistance(distance);

                            if (!pastLandCommand) {
                                if (!isGate && (lastNavTargetVI != settingsItem || linkStartToHome)) {
                                    double legAzimuth, legDistance, legAltDifference;
                                    calcPrevWaypointValues(item, lastNavTargetVI, &legAzimuth, &legDistance, &legAltDifference);
                                    if (!noCoordinateTakeoffItem || lastNavTargetVI != settingsItem) {
                                        _updateGradientRange(controllerVehicle, item, legDistance, legAltDifference);
                                    } else if (!controllerVehicle->fixedWing()) {
                                        // The leg starts above home. A fixed wing climbs on its takeoff heading, so where its leg starts is unknown.
                                        _updateGradientRange(controllerVehicle, item, legDistance, item->amslEntryAlt() - noCoordinateTakeoffItem->amslExitAlt());
                                    }
                                }

                                // Calculate time/distance
                                double hoverTime = distance / _status.hoverSpeed;
                                double cruiseTime = distance / _status.cruiseSpeed;
                                _addTimeDistance(
                                    controllerVehicle, _status.vtolMode == QGCMAVLink::VehicleClassMultiRotor, hoverTime, cruiseTime, 0, distance, item->sequenceNumber());
                            }
                        }

                        item->setAltDifference(altDifference);
                        item->setAzimuth(azimuth);
                        item->setDistanceFromStart(totalHorizontalDistance);

                        _status.maxTelemetryDistance = qMax(_status.maxTelemetryDistance, calcDistanceToHome(item, settingsItem));
                    }

                    if (!pastLandCommand) {
                        // The item's own delay is already in the total, but is spent after arrival
                        timeFromStart = _status.totalTime - item->additionalTimeDelay();
                    }

                    if (complexItem) {
                        // Add in distance/time inside complex items as well
                        double distance = complexItem->complexDistance();
                        _status.maxTelemetryDistance = qMax(_status.maxTelemetryDistance, complexItem->greatestDistanceTo(complexItem->exitCoordinate()));

                        if (!pastLandCommand) {
                            double hoverTime = distance / _status.hoverSpeed;
                            double cruiseTime = distance / _status.cruiseSpeed;
                            _addTimeDistance(controllerVehicle, _status.vtolMode == QGCMAVLink::VehicleClassMultiRotor, hoverTime, cruiseTime, 0, distance, item->sequenceNumber());
                        }

                        totalHorizontalDistance += distance;
                    } else if (simpleItem->mavCommand() == MAV_CMD_NAV_LOITER_TURNS) {
                        const double distance = simpleItem->loiterDistance();

                        if (!pastLandCommand) {
                            const double hoverTime = distance / _status.hoverSpeed;
                            const double cruiseTime = distance / _status.cruiseSpeed;
                            _addTimeDistance(controllerVehicle, _status.vtolMode == QGCMAVLink::VehicleClassMultiRotor, hoverTime, cruiseTime, 0, distance, item->sequenceNumber());
                        }

                        totalHorizontalDistance += distance;
                    }

                    lastFlyThroughVI = item;
                    if (!isGate) {
                        lastNavTargetVI = item;
                    }
                }
            }
        }

        item->setTimeFromStart(timeFromStart);

        // Speed, VTOL states changes are processed last since they take affect on the next item

        double newSpeed = item->specifiedFlightSpeed();
        if (!qIsNaN(newSpeed)) {
            if (controllerVehicle->multiRotor()) {
                _status.hoverSpeed = newSpeed;
            } else if (controllerVehicle->vtol()) {
                if (_status.vtolMode == QGCMAVLink::VehicleClassMultiRotor) {
                    _status.hoverSpeed = newSpeed;
                } else {
                    _status.cruiseSpeed = newSpeed;
                }
            } else {
                _status.cruiseSpeed = newSpeed;
            }
            _status.vehicleSpeed = newSpeed;
        }

        // Update VTOL state
        if (simpleItem && controllerVehicle->vtol()) {
            switch (simpleItem->command()) {
            case MAV_CMD_NAV_TAKEOFF:
                _status.vtolMode = TakeoffMissionItem::isVTOLMulticopterTakeoff(controllerVehicle, simpleItem->mavCommand())
                    ? QGCMAVLink::VehicleClassMultiRotor
                    : QGCMAVLink::VehicleClassFixedWing;
                break;
            case MAV_CMD_NAV_VTOL_TAKEOFF:  // Vehicle goes straight up and then transitions to FW
            case MAV_CMD_NAV_LAND:
                _status.vtolMode = QGCMAVLink::VehicleClassFixedWing;
                break;
            case MAV_CMD_NAV_VTOL_LAND:
                _status.vtolMode = QGCMAVLink::VehicleClassMultiRotor;
                break;
            case MAV_CMD_DO_VTOL_TRANSITION: {
                int transitionState = simpleItem->missionItem().param1();
                if (transitionState == MAV_VTOL_STATE_MC) {
                    _status.vtolMode = QGCMAVLink::VehicleClassMultiRotor;
                } else if (transitionState == MAV_VTOL_STATE_FW) {
                    _status.vtolMode = QGCMAVLink::VehicleClassFixedWing;
                }
                break;
            }
            default:
                break;
            }
        }

        if (item->isLandCommand()) {
            pastLandCommand = true;
        }
    }
    lastFlyThroughVI->setMissionVehicleYaw(_status.vehicleYaw);

    // Add the information for the final segment back to home
    if (foundRTL && lastFlyThroughVI != settingsItem && homePositionValid) {
        // The return leg is always straight: home is never a spline target
        const double distance = lastFlyThroughVI->exitCoordinate().distanceTo(settingsItem->entryCoordinate());
        const double altDifference = lastFlyThroughVI->amslExitAlt() - settingsItem->amslExitAlt();

        if (!pastLandCommand) {
            // Calculate time/distance
            double hoverTime = distance / _status.hoverSpeed;
            double cruiseTime = distance / _status.cruiseSpeed;
            // An item that follows the terrain has no altitude to descend from
            double landTime = qIsNaN(altDifference) ? 0.0 : qAbs(altDifference) / appSettings->offlineEditingDescentSpeed()->rawValue().toDouble();
            _addTimeDistance(controllerVehicle, _status.vtolMode == QGCMAVLink::VehicleClassMultiRotor, hoverTime, cruiseTime, landTime, distance, -1);
        }
    }

    _status.totalDistance = totalHorizontalDistance;

    if (_status.mAhBattery != 0 && _status.batteryChangePoint == -1) {
        _status.batteryChangePoint = 0;
    }

    // Walk the list flagging the items that are below the terrain
    for (int i = 0; i < visualItems->count(); i++) {
        VisualMissionItem* item = qobject_cast<VisualMissionItem*>(visualItems->get(i));

        if (item->specifiesCoordinate()) {
            const double terrainAltitude = item->terrainAltitude();
            item->setTerrainCollision(!qIsNaN(terrainAltitude) && item->amslEntryAlt() < terrainAltitude);
        }
    }
}

// The segment leaving prevItem when the leg to currentItem is flown as a spline, otherwise null
static const FlightPathSegment* splineLegSegment(VisualMissionItem* currentItem, VisualMissionItem* prevItem)
{
    const FlightPathSegment* segment = prevItem->simpleFlightPathSegment();
    if (!segment || segment->splineSampleDistances().count() < 2 || segment->coordinate2() != currentItem->entryCoordinate()) {
        return nullptr;
    }
    return segment;
}

void MissionFlightStatusCalculator::calcPrevWaypointValues(VisualMissionItem* currentItem, VisualMissionItem* prevItem, double* azimuth, double* distance, double* altDifference)
{
    QGeoCoordinate currentCoord = currentItem->entryCoordinate();
    QGeoCoordinate prevCoord = prevItem->exitCoordinate();

    *altDifference = currentItem->amslEntryAlt() - prevItem->amslExitAlt();
    *azimuth = calcArrivalAzimuth(currentItem, prevItem);

    // A spline leg is flown along its curve, which is longer than the chord between the waypoints
    const FlightPathSegment* splineSegment = splineLegSegment(currentItem, prevItem);
    *distance = splineSegment ? splineSegment->totalDistance() : prevCoord.distanceTo(currentCoord);
}

double MissionFlightStatusCalculator::calcArrivalAzimuth(VisualMissionItem* currentItem, VisualMissionItem* prevItem)
{
    // A spline leg arrives along the curve's end tangent rather than along the chord
    const FlightPathSegment* splineSegment = splineLegSegment(currentItem, prevItem);
    if (splineSegment) {
        const QVariantList& splinePath = splineSegment->splinePath();
        return splinePath[splinePath.count() - 2].value<QGeoCoordinate>().azimuthTo(splinePath.last().value<QGeoCoordinate>());
    }
    return prevItem->exitCoordinate().azimuthTo(currentItem->entryCoordinate());
}

double MissionFlightStatusCalculator::calcDistanceToHome(VisualMissionItem* currentItem, VisualMissionItem* homeItem)
{
    QGeoCoordinate currentCoord = currentItem->entryCoordinate();
    QGeoCoordinate homeCoord = homeItem->exitCoordinate();

    return homeCoord.distanceTo(currentCoord);
}

bool MissionFlightStatusCalculator::_inForwardFlight(const Vehicle* controllerVehicle) const
{
    return controllerVehicle->fixedWing() || (controllerVehicle->vtol() && _status.vtolMode == QGCMAVLink::VehicleClassFixedWing);
}

void MissionFlightStatusCalculator::_setGradientRangeUnknown()
{
    _gradientRangeKnown = false;
    _status.minGradient = qQNaN();
    _status.maxGradient = qQNaN();
}

void MissionFlightStatusCalculator::_updateGradientRange(Vehicle* controllerVehicle, const VisualMissionItem* item, double distance, double altDifference)
{
    if (!_gradientRangeKnown || !_inForwardFlight(controllerVehicle) || distance <= 0.0) {
        return;
    }

    // These change altitude at the item, not along the leg to it
    const auto* const simpleItem = qobject_cast<const SimpleMissionItem*>(item);
    const FirmwarePlugin* const firmwarePlugin = controllerVehicle->firmwarePlugin();
    const bool verticalLand = simpleItem &&
        (simpleItem->mavCommand() == MAV_CMD_NAV_VTOL_LAND ||
         (simpleItem->mavCommand() == MAV_CMD_NAV_LAND && firmwarePlugin->isCapable(controllerVehicle, FirmwarePlugin::VTOLVerticalLandCapability)));
    if (verticalLand) {
        return;
    }
    const auto* const landingItem = qobject_cast<const LandingComplexItem*>(item);
    const bool loiterToAlt = (simpleItem && simpleItem->mavCommand() == MAV_CMD_NAV_LOITER_TO_ALT) || (landingItem && landingItem->useLoiterToAlt()->rawValue().toBool());
    if (loiterToAlt && !firmwarePlugin->isCapable(controllerVehicle, FirmwarePlugin::LoiterToAltSlopeCapability)) {
        return;
    }

    if (qIsNaN(altDifference)) {
        // The unknown leg could be the steepest
        _setGradientRangeUnknown();
        return;
    }

    const double gradient = qRadiansToDegrees(qAtan(altDifference / distance));
    // fmin and fmax ignore the initial NaN
    _status.minGradient = std::fmin(_status.minGradient, gradient);
    _status.maxGradient = std::fmax(_status.maxGradient, gradient);
}

void MissionFlightStatusCalculator::_updateBatteryInfo(int waypointIndex)
{
    if (_status.mAhBattery != 0) {
        _status.hoverAmpsTotal = (_status.hoverTime / 60.0) * _status.hoverAmps;
        _status.cruiseAmpsTotal = (_status.cruiseTime / 60.0) * _status.cruiseAmps;
        _status.batteriesRequired = ceil((_status.hoverAmpsTotal + _status.cruiseAmpsTotal) / _status.ampMinutesAvailable);
        if (waypointIndex != -1 && _status.batteriesRequired == 2 && _status.batteryChangePoint == -1) {
            _status.batteryChangePoint = waypointIndex - 1;
        }
    }
}

void MissionFlightStatusCalculator::_addHoverTime(double hoverTime, double hoverDistance, int waypointIndex)
{
    _status.totalTime += hoverTime;
    _status.hoverTime += hoverTime;
    _status.hoverDistance += hoverDistance;
    _status.plannedDistance += hoverDistance;
    _updateBatteryInfo(waypointIndex);
}

void MissionFlightStatusCalculator::_addCruiseTime(double cruiseTime, double cruiseDistance, int waypointIndex)
{
    _status.totalTime += cruiseTime;
    _status.cruiseTime += cruiseTime;
    _status.cruiseDistance += cruiseDistance;
    _status.plannedDistance += cruiseDistance;
    _updateBatteryInfo(waypointIndex);
}

void MissionFlightStatusCalculator::_addTimeDistance(Vehicle* controllerVehicle, bool vtolInHover, double hoverTime, double cruiseTime, double extraTime, double distance,
                                                     int seqNum)
{
    if (controllerVehicle->vtol()) {
        if (vtolInHover) {
            _addHoverTime(hoverTime, distance, seqNum);
            _addHoverTime(extraTime, 0, -1);
        } else {
            _addCruiseTime(cruiseTime, distance, seqNum);
            _addCruiseTime(extraTime, 0, -1);
        }
    } else {
        if (controllerVehicle->multiRotor()) {
            _addHoverTime(hoverTime, distance, seqNum);
            _addHoverTime(extraTime, 0, -1);
        } else {
            _addCruiseTime(cruiseTime, distance, seqNum);
            _addCruiseTime(extraTime, 0, -1);
        }
    }
}
