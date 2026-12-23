#pragma once

#include <QtCore/QList>
#include <QtCore/QSet>

#include "MissionFlightStatus.h"

class AppSettings;
class ComplexMissionItem;
class MissionSettingsItem;
class PlanViewSettings;
class QmlObjectListModel;
class SimpleMissionItem;
class Vehicle;
class VisualMissionItem;

/// \brief Computes mission flight status (distances, times, battery, altitude range)
///
/// from a list of visual mission items and vehicle properties.
/// Extracted from MissionController to reduce its complexity.
///
class MissionFlightStatusCalculator
{
public:
    /// Resets the flight status fields to defaults based on vehicle properties.
    void reset(Vehicle* controllerVehicle, Vehicle* managerVehicle, bool missionStartsInVTOLMulticopterMode);

    /// Runs the full recalculation over all visual items, updating per-item
    /// display properties and computing aggregate flight statistics.
    void recalc(QmlObjectListModel* visualItems, MissionSettingsItem* settingsItem, Vehicle* controllerVehicle, Vehicle* managerVehicle, AppSettings* appSettings,
                PlanViewSettings* planViewSettings, bool missionStartsInVTOLMulticopterMode);

    const MissionFlightStatus_t& status() const { return _status; }
    double minAMSLAltitude() const { return _minAMSLAltitude; }
    double maxAMSLAltitude() const { return _maxAMSLAltitude; }

    /// Cost of one iteration of an endless (repeat < 0) MAV_CMD_DO_JUMP loop, summed over all such
    /// loops. Zero when the mission has no endless jump loop. Used for the "(+loop*n)" repeat
    /// display, since the walk flies an endless loop only once.
    double endlessLoopTime() const { return _endlessLoopTime; }
    double endlessLoopDistance() const { return _endlessLoopDistance; }
    double rtlDistance() const { return _rtlDistance; }

    static void calcPrevWaypointValues(VisualMissionItem* currentItem, VisualMissionItem* prevItem, double* azimuth, double* distance, double* altDifference);
    /// Heading the vehicle arrives at currentItem with, coming from prevItem
    static double calcArrivalAzimuth(VisualMissionItem* currentItem, VisualMissionItem* prevItem);
    static double calcDistanceToHome(VisualMissionItem* currentItem, VisualMissionItem* homeItem);

    /// Builds the order items are flown, following MAV_CMD_DO_JUMP control flow so repeated
    /// segments (finite jump loops) are visited once per repetition. Endless (repeat < 0) jumps
    /// stay in the single-pass display walk; their per-iteration cost is reported by
    /// endlessLoopTime()/endlessLoopDistance(). Without jumps this is list order.
    QList<int> buildFlightWalk(QmlObjectListModel* visualItems) const;

private:
    struct EndlessLoop
    {
        QList<int> walk;
        QSet<int> costVisits;
    };

    void _recalc(QmlObjectListModel* visualItems, MissionSettingsItem* settingsItem, Vehicle* controllerVehicle, Vehicle* managerVehicle, AppSettings* appSettings,
                 PlanViewSettings* planViewSettings, bool missionStartsInVTOLMulticopterMode, const QList<int>& flightWalk, bool calculateEndlessLoopCosts,
                 const QSet<int>& endlessLoopVisits);
    QList<int> _buildFlightWalk(QmlObjectListModel* visualItems) const;
    EndlessLoop _findEndlessLoop(QmlObjectListModel* visualItems) const;

    void _updateBatteryInfo(int waypointIndex);
    void _addHoverTime(double hoverTime, double hoverDistance, int waypointIndex);
    void _addCruiseTime(double cruiseTime, double cruiseDistance, int waypointIndex);
    void _addTimeDistance(Vehicle* controllerVehicle, bool vtolInHover, double hoverTime, double cruiseTime, double extraTime, double distance, int seqNum);

    /// Returns the index of the visual item whose sequenceNumber matches, or -1 if none.
    int _findItemIndexBySequenceNumber(QmlObjectListModel* visualItems, double sequenceNumber) const;

    MissionFlightStatus_t _status{};
    double _minAMSLAltitude = 0;
    double _maxAMSLAltitude = 0;
    double _endlessLoopTime = 0;
    double _endlessLoopDistance = 0;
    double _rtlDistance = 0;
};
