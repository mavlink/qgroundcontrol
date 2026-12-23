#include "MissionFlightStatusCalculator.h"

#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QSet>
#include <QtMath>

#include "AppSettings.h"
#include "ComplexMissionItem.h"
#include "FirmwarePlugin.h"
#include "FlightPathSegment.h"
#include "MissionSettingsItem.h"
#include "PlanViewSettings.h"
#include "QGCLoggingCategory.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"
#include "TakeoffMissionItem.h"
#include "Vehicle.h"
#include "VisualMissionItem.h"

QGC_LOGGING_CATEGORY(MissionFlightStatusCalculatorLog, "PlanManager.MissionFlightStatusCalculator")

void MissionFlightStatusCalculator::reset(Vehicle* controllerVehicle, Vehicle* managerVehicle, bool missionStartsInVTOLMulticopterMode)
{
    _status.totalDistance = 0.0;
    _status.plannedDistance = 0.0;
    _status.maxTelemetryDistance = 0.0;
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

    _endlessLoopTime = 0;
    _endlessLoopDistance = 0;
    _rtlDistance = 0;

    controllerVehicle->firmwarePlugin()->batteryConsumptionData(controllerVehicle, _status.mAhBattery, _status.hoverAmps, _status.cruiseAmps);
    if (_status.mAhBattery != 0) {
        double batteryPercentRemainingAnnounce = SettingsManager::instance()->appSettings()->batteryPercentRemainingAnnounce()->rawValue().toDouble();
        _status.ampMinutesAvailable = static_cast<double>(_status.mAhBattery) / 1000.0 * 60.0 * ((100.0 - batteryPercentRemainingAnnounce) / 100.0);
    }
}

void MissionFlightStatusCalculator::recalc(QmlObjectListModel* visualItems, MissionSettingsItem* settingsItem, Vehicle* controllerVehicle, Vehicle* managerVehicle,
                                           AppSettings* appSettings, PlanViewSettings* planViewSettings, bool missionStartsInVTOLMulticopterMode)
{
    const EndlessLoop endlessLoop = _findEndlessLoop(visualItems);
    const QList<int> displayWalk = buildFlightWalk(visualItems);
    if (endlessLoop.walk.isEmpty()) {
        _recalc(visualItems, settingsItem, controllerVehicle, managerVehicle, appSettings, planViewSettings, missionStartsInVTOLMulticopterMode, displayWalk, false, {});
        return;
    }

    const auto recalcWalk = [&](const QList<int>& walk, bool calculateEndlessLoopCosts, const QSet<int>& endlessLoopVisits) {
        _recalc(visualItems, settingsItem, controllerVehicle, managerVehicle, appSettings, planViewSettings, missionStartsInVTOLMulticopterMode, walk, calculateEndlessLoopCosts,
                endlessLoopVisits);
    };

    // Cost the detected cycle separately so its repeated visits do not inflate the displayed mission.
    recalcWalk(endlessLoop.walk, true, endlessLoop.costVisits);
    const double endlessLoopTime = _endlessLoopTime;
    const double endlessLoopDistance = _endlessLoopDistance;
    recalcWalk(displayWalk, false, {});
    _endlessLoopTime = endlessLoopTime;
    _endlessLoopDistance = endlessLoopDistance;
}

void MissionFlightStatusCalculator::_recalc(QmlObjectListModel* visualItems, MissionSettingsItem* settingsItem, Vehicle* controllerVehicle, Vehicle* managerVehicle,
                                            AppSettings* appSettings, PlanViewSettings* planViewSettings, bool missionStartsInVTOLMulticopterMode, const QList<int>& flightWalk,
                                            bool calculateEndlessLoopCosts, const QSet<int>& endlessLoopVisits)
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

    _minAMSLAltitude = _maxAMSLAltitude = qQNaN();

    reset(controllerVehicle, managerVehicle, missionStartsInVTOLMulticopterMode);

    bool linkStartToHome = false;
    bool foundRTL = false;
    bool pastLandCommand = false;
    double totalHorizontalDistance = 0;

    // Walk the mission in flight order, following MAV_CMD_DO_JUMP control flow, so repeated
    // segments (jump loops) are counted once per repetition. Without jumps the walk visits every
    // item in list order, matching the previous behaviour.
    QSet<int> firstPassItems;

    // Per-visit costs let an endless DO_JUMP loop cost one cyclic iteration, including item delays
    // and internal costs without depending on the path taken to reach the loop target.
    struct VisitCost
    {
        double distance = 0;
        double time = 0;
        double incomingDistance = 0;
        double incomingTime = 0;
        double timePerMeter = 0;
        bool pastLandCommand = false;
        bool foundRTL = false;
    };
    QList<VisitCost> visitCosts;
    visitCosts.resize(flightWalk.count());
    const auto currentTimePerMeter = [this, controllerVehicle]() {
        const bool useHoverSpeed = controllerVehicle->vtol() ? _status.vtolMode == QGCMAVLink::VehicleClassMultiRotor : controllerVehicle->multiRotor();
        const double speed = useHoverSpeed ? _status.hoverSpeed : _status.cruiseSpeed;
        return speed > 0.0 ? 1.0 / speed : 0.0;
    };

    // The cyclic pass can visit items which the display pass skips, so reset all per-item display state.
    for (int i = 0; i < visualItems->count(); i++) {
        VisualMissionItem* item = qobject_cast<VisualMissionItem*>(visualItems->get(i));
        item->setAltDifference(0);
        item->setAzimuth(0);
        item->setDistance(0);
        item->setDistanceFromStart(0);
        item->setMissionVehicleYaw(qQNaN());
    }

    for (int w = 0; w < flightWalk.count(); w++) {
        const int i = flightWalk[w];
        VisualMissionItem* item = qobject_cast<VisualMissionItem*>(visualItems->get(i));
        SimpleMissionItem* simpleItem = qobject_cast<SimpleMissionItem*>(item);
        ComplexMissionItem* complexItem = qobject_cast<ComplexMissionItem*>(item);
        const bool firstPass = !firstPassItems.contains(i);

        firstPassItems.insert(i);

        auto& cost = visitCosts[w];
        cost.timePerMeter = currentTimePerMeter();
        const double startDistance = totalHorizontalDistance;
        const double startTime = _status.totalTime;
        double incomingDistance = 0;
        double incomingTime = 0;

        if (simpleItem && simpleItem->mavCommand() == MAV_CMD_NAV_RETURN_TO_LAUNCH) {
            foundRTL = true;
        }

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
        if ((i != 0 || !firstPass) && !foundRTL) {
            if (i == 0) {
                // A jump back to the home item must link the following waypoint to home.
                linkStartToHome = true;
            }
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
                }
            }

            if (!pastLandCommand) {
                _addTimeDistance(controllerVehicle, _status.vtolMode == QGCMAVLink::VehicleClassMultiRotor, 0, 0, item->additionalTimeDelay(), 0, -1);
            }

            if (item->specifiesCoordinate()) {
                // Keep track of the min/max AMSL altitude for the entire mission
                if (simpleItem) {
                    double amslAltitude = item->amslEntryAlt();
                    _minAMSLAltitude = std::fmin(_minAMSLAltitude, amslAltitude);
                    _maxAMSLAltitude = std::fmax(_maxAMSLAltitude, amslAltitude);
                } else {
                    // Complex item
                    double complexMinAMSLAltitude = complexItem->minAMSLAltitude();
                    double complexMaxAMSLAltitude = complexItem->maxAMSLAltitude();
                    _minAMSLAltitude = std::fmin(_minAMSLAltitude, complexMinAMSLAltitude);
                    _maxAMSLAltitude = std::fmax(_maxAMSLAltitude, complexMaxAMSLAltitude);
                }

                if (!item->isStandaloneCoordinate()) {
                    firstCoordinateItem = false;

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
                        if (firstPass) {
                            simpleItem->setMissionVehicleYaw(_status.vehicleYaw);
                        }
                    }

                    if (lastFlyThroughVI != settingsItem || linkStartToHome) {
                        // This is a subsequent waypoint or we are forcing the first waypoint back to home
                        double azimuth, distance, altDifference;

                        calcPrevWaypointValues(item, lastFlyThroughVI, &azimuth, &distance, &altDifference);

                        // If the last waypoint was a land command, there's a discontinuity at this point
                        if (!lastFlyThroughVI->isLandCommand()) {
                            incomingDistance = distance;
                            totalHorizontalDistance += distance;
                            if (firstPass) {
                                item->setDistance(distance);
                            }

                            if (!pastLandCommand) {
                                // Calculate time/distance
                                double hoverTime = distance / _status.hoverSpeed;
                                double cruiseTime = distance / _status.cruiseSpeed;
                                const double timeBeforeLeg = _status.totalTime;
                                _addTimeDistance(
                                    controllerVehicle, _status.vtolMode == QGCMAVLink::VehicleClassMultiRotor, hoverTime, cruiseTime, 0, distance, item->sequenceNumber());
                                incomingTime = _status.totalTime - timeBeforeLeg;
                            }
                        }

                        if (firstPass) {
                            item->setAltDifference(altDifference);
                            item->setAzimuth(azimuth);
                            item->setDistanceFromStart(totalHorizontalDistance);
                        }

                        _status.maxTelemetryDistance = qMax(_status.maxTelemetryDistance, calcDistanceToHome(item, settingsItem));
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
                }
            }
        }

        // Cost one actual cyclic iteration at the detector-selected visits for the "(+loop*n)"
        // repeat display. Each visit stores its intrinsic cost and the incoming leg actually counted
        // by the recalc, including land and RTL discontinuities.
        if (calculateEndlessLoopCosts && endlessLoopVisits.contains(w) && !foundRTL && simpleItem && simpleItem->mavCommand() == MAV_CMD_DO_JUMP &&
            simpleItem->missionItem().param2() < 0) {
            const int target = _findItemIndexBySequenceNumber(visualItems, simpleItem->missionItem().param1());
            if (target >= 0 && target < visualItems->count() && target != i && w > 0) {
                // Use the latest target visit: earlier finite jumps may already have added legs
                // which are not part of the endless iteration. The repeated cycles keep this
                // target visit in the stabilized portion of the walk for forward and backward jumps.
                int targetWalkIndex = -1;
                for (int previous = w - 1; previous >= 0; --previous) {
                    if (flightWalk[previous] == target) {
                        targetWalkIndex = previous;
                        break;
                    }
                }
                if (targetWalkIndex >= 0) {
                    QList<VisualMissionItem*> coordinates;
                    double loopDistance = 0;
                    double loopTime = 0;
                    bool firstCoordinate = true;
                    bool loopPastLandCommand = visitCosts[targetWalkIndex].pastLandCommand;
                    bool loopFoundRTL = visitCosts[targetWalkIndex].foundRTL;
                    for (int index = targetWalkIndex; index < w; ++index) {
                        VisualMissionItem* loopItem = qobject_cast<VisualMissionItem*>(visualItems->get(flightWalk[index]));
                        if (!loopItem) {
                            continue;
                        }
                        const auto& itemCost = visitCosts[index];
                        const bool wasPastLandCommand = loopPastLandCommand;
                        loopPastLandCommand = loopPastLandCommand || itemCost.pastLandCommand;
                        loopFoundRTL = loopFoundRTL || itemCost.foundRTL;
                        loopDistance += itemCost.distance;
                        loopTime += itemCost.time;
                        const bool isCoordinate = loopItem->specifiesCoordinate() && !loopItem->isStandaloneCoordinate();
                        if (!isCoordinate) {
                            loopDistance += itemCost.incomingDistance;
                            loopTime += itemCost.incomingTime;
                        } else {
                            if (firstCoordinate) {
                                firstCoordinate = false;
                            } else if (coordinates.count() == 1 && coordinates.first()->sequenceNumber() == 0) {
                                // A jump to home links the first outbound leg even when the initial
                                // home leg was not counted because the mission has no takeoff item.
                                double azimuth, distance, altDifference;
                                calcPrevWaypointValues(loopItem, coordinates.last(), &azimuth, &distance, &altDifference);
                                loopDistance += distance;
                                if (!wasPastLandCommand) {
                                    loopTime += distance * itemCost.timePerMeter;
                                }
                            } else {
                                loopDistance += itemCost.incomingDistance;
                                loopTime += itemCost.incomingTime;
                            }
                            coordinates.append(loopItem);
                        }
                    }
                    if (!coordinates.isEmpty() && !loopFoundRTL) {
                        double azimuth, returnDistance, altDifference;
                        calcPrevWaypointValues(coordinates.first(), coordinates.last(), &azimuth, &returnDistance, &altDifference);
                        if (!coordinates.last()->isLandCommand()) {
                            loopDistance += returnDistance;
                        }
                        if (!loopPastLandCommand) {
                            loopTime += returnDistance * cost.timePerMeter;
                        }
                    }
                    _endlessLoopDistance += loopDistance;
                    _endlessLoopTime += loopTime;
                }
            }
        }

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

        cost.distance = totalHorizontalDistance - startDistance - incomingDistance;
        cost.time = _status.totalTime - startTime - incomingTime;
        cost.incomingDistance = incomingDistance;
        cost.incomingTime = incomingTime;
        cost.pastLandCommand = pastLandCommand;
        cost.foundRTL = foundRTL;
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
            _rtlDistance = distance;
            _addTimeDistance(controllerVehicle, _status.vtolMode == QGCMAVLink::VehicleClassMultiRotor, hoverTime, cruiseTime, landTime, distance, -1);
        }
    }

    _status.totalDistance = totalHorizontalDistance;

    if (_status.mAhBattery != 0 && _status.batteryChangePoint == -1) {
        _status.batteryChangePoint = 0;
    }

    if (linkStartToHome) {
        // Home position is taken into account for min/max values
        _minAMSLAltitude = std::fmin(_minAMSLAltitude, settingsItem->plannedHomePositionAltitude()->rawValue().toDouble());
        _maxAMSLAltitude = std::fmax(_maxAMSLAltitude, settingsItem->plannedHomePositionAltitude()->rawValue().toDouble());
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

MissionFlightStatusCalculator::EndlessLoop MissionFlightStatusCalculator::_findEndlessLoop(QmlObjectListModel* visualItems) const
{
    bool hasEndlessJump = false;
    for (int i = 0; i < visualItems->count(); ++i) {
        SimpleMissionItem* simpleItem = qobject_cast<SimpleMissionItem*>(visualItems->get(i));
        if (simpleItem && simpleItem->mavCommand() == MAV_CMD_DO_JUMP && simpleItem->missionItem().param2() < 0) {
            hasEndlessJump = true;
            break;
        }
    }
    if (!hasEndlessJump) {
        return {};
    }

    // Finite repeat counters only decrease. A repeated program counter with the same counters is
    // therefore a real cycle; merely revisiting an item in the bounded walk is not sufficient.
    static constexpr int MaxWalkSteps = 100000;
    QHash<int, int> jumpsRemaining;
    QHash<int, QList<QHash<int, int>>> seenStates;
    QHash<int, QList<int>> seenPathIndices;
    QList<int> path;
    int pc = 0;

    for (int step = 0; step < MaxWalkSteps && pc >= 0 && pc < visualItems->count(); ++step) {
        auto& states = seenStates[pc];
        auto& pathIndices = seenPathIndices[pc];
        int cycleStart = -1;
        for (int i = 0; i < states.count(); ++i) {
            if (states[i] == jumpsRemaining) {
                cycleStart = pathIndices[i];
                break;
            }
        }
        if (cycleStart >= 0) {
            EndlessLoop result;
            const QList<int> cycle = path.mid(cycleStart);
            const int costCycleStart = path.count() + cycle.count();
            result.walk = path;
            // The last two cycles give every endless jump a complete target-to-jump segment while
            // keeping target visits in stabilized cycles, even for home or forward targets.
            for (int i = cycleStart; i < path.count(); ++i) {
                SimpleMissionItem* simpleItem = qobject_cast<SimpleMissionItem*>(visualItems->get(path[i]));
                if (simpleItem && simpleItem->mavCommand() == MAV_CMD_DO_JUMP && simpleItem->missionItem().param2() < 0) {
                    result.costVisits.insert(costCycleStart + i - cycleStart);
                }
            }
            result.walk.append(cycle);
            result.walk.append(cycle);
            return result;
        }
        states.append(jumpsRemaining);
        pathIndices.append(path.count());
        path.append(pc);

        VisualMissionItem* item = qobject_cast<VisualMissionItem*>(visualItems->get(pc));
        SimpleMissionItem* simpleItem = qobject_cast<SimpleMissionItem*>(item);
        if (simpleItem && simpleItem->mavCommand() == MAV_CMD_NAV_RETURN_TO_LAUNCH) {
            break;
        }
        if (!simpleItem || simpleItem->mavCommand() != MAV_CMD_DO_JUMP) {
            ++pc;
            continue;
        }

        const double repeat = simpleItem->missionItem().param2();
        const int target = _findItemIndexBySequenceNumber(visualItems, simpleItem->missionItem().param1());
        const bool validTarget = (target >= 0 && target < visualItems->count() && target != pc);
        bool doJump = false;
        if (repeat < 0 && validTarget) {
            doJump = true;
        } else {
            auto it = jumpsRemaining.find(pc);
            if (it != jumpsRemaining.end()) {
                if (it.value() > 0) {
                    it.value()--;
                    doJump = true;
                }
            } else if (repeat >= 1) {
                jumpsRemaining[pc] = static_cast<int>(qMin(repeat, static_cast<double>(MaxWalkSteps))) - 1;
                doJump = true;
            }
        }
        if (doJump && validTarget) {
            pc = target;
        } else {
            ++pc;
        }
    }

    return {};
}

QList<int> MissionFlightStatusCalculator::buildFlightWalk(QmlObjectListModel* visualItems) const
{
    return _buildFlightWalk(visualItems);
}

QList<int> MissionFlightStatusCalculator::_buildFlightWalk(QmlObjectListModel* visualItems) const
{
    // Follows MAV_CMD_DO_JUMP control flow so the returned order matches how the vehicle actually
    // flies the mission. param2 is the repeat count: a positive value jumps that many times. The
    // display walk follows each endless jump at most once before falling through, which bounds the
    // walk and lets later items and loops be visited.
    static constexpr int MaxWalkSteps = 100000;

    QList<int> walk;
    QHash<int, int> jumpsRemaining;  // DO_JUMP item index -> repeats left
    QSet<int> endlessJumps;
    QSet<int> visitedItems;
    int pc = 0;
    int steps = 0;

    while (pc >= 0 && pc < visualItems->count()) {
        if (++steps > MaxWalkSteps) {
            qCWarning(MissionFlightStatusCalculatorLog) << "Flight walk hit step limit (huge DO_JUMP repeat count?)";
            break;
        }
        walk.append(pc);
        visitedItems.insert(pc);

        VisualMissionItem* item = qobject_cast<VisualMissionItem*>(visualItems->get(pc));
        SimpleMissionItem* simpleItem = qobject_cast<SimpleMissionItem*>(item);

        if (simpleItem && simpleItem->mavCommand() == MAV_CMD_NAV_RETURN_TO_LAUNCH) {
            break;
        }

        if (simpleItem && simpleItem->mavCommand() == MAV_CMD_DO_JUMP) {
            const double repeat = simpleItem->missionItem().param2();
            const int target = _findItemIndexBySequenceNumber(visualItems, simpleItem->missionItem().param1());
            const bool validTarget = (target >= 0 && target < visualItems->count() && target != pc);

            bool doJump = false;
            if (repeat < 0 && validTarget) {
                if (!endlessJumps.contains(pc)) {
                    endlessJumps.insert(pc);
                    // Follow a forward target once, but do not repeat a target already visited.
                    doJump = !visitedItems.contains(target);
                }
                // A second visit falls through so later items and loops remain reachable.
            } else {
                auto it = jumpsRemaining.find(pc);
                if (it != jumpsRemaining.end()) {
                    if (it.value() > 0) {
                        it.value()--;
                        doJump = true;
                    }
                    // it.value() == 0: repeats used up, fall through to the next item
                } else if (repeat >= 1) {
                    // Clamp so a pathological repeat count cannot overflow the cast; the step cap bounds the walk
                    jumpsRemaining[pc] = static_cast<int>(qMin(repeat, static_cast<double>(MaxWalkSteps))) - 1;
                    doJump = true;
                }
                // Zero and invalid targets fall through to the next item.
            }

            if (doJump && validTarget) {
                pc = target;
                continue;
            }
            // Invalid or self target: fall through to the next item
        }

        pc++;
    }

    return walk;
}

int MissionFlightStatusCalculator::_findItemIndexBySequenceNumber(QmlObjectListModel* visualItems, double sequenceNumber) const
{
    const int seq = static_cast<int>(sequenceNumber);
    for (int i = 0; i < visualItems->count(); i++) {
        VisualMissionItem* item = qobject_cast<VisualMissionItem*>(visualItems->get(i));
        if (item && item->sequenceNumber() == seq) {
            return i;
        }
    }
    return -1;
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
