#pragma once

#include "SimpleMissionItem.h"

class PlanMasterController;
class MissionSettingsItem;
class Vehicle;

/// \brief Takeoff mission item is a special case of a SimpleMissionItem which supports Launch Location display/editing
/// which is tied to home position.

class TakeoffMissionItem : public SimpleMissionItem
{
    Q_OBJECT

public:
    // Note: forLoad = true indicates that TakeoffMissionItem::load will be called onthe item
    TakeoffMissionItem(PlanMasterController* masterController, bool flyView, MissionSettingsItem* settingsItem, bool forLoad);
    TakeoffMissionItem(MAV_CMD takeoffCmd, PlanMasterController* masterController, bool flyView, MissionSettingsItem* settingsItem, bool forLoad);
    TakeoffMissionItem(const MissionItem& missionItem, PlanMasterController* masterController, bool flyView, MissionSettingsItem* settingsItem, bool forLoad);

    // clang-format off
    Q_PROPERTY(QGeoCoordinate launchCoordinate            READ launchCoordinate            WRITE _setLaunchCoordinate            NOTIFY launchCoordinateChanged)
    Q_PROPERTY(bool           launchTakeoffAtSameLocation READ launchTakeoffAtSameLocation WRITE _setLaunchTakeoffAtSameLocation NOTIFY launchTakeoffAtSameLocationChanged)
    Q_PROPERTY(bool           homePositionFromVehicle     READ homePositionFromVehicle                                           NOTIFY homePositionFromVehicleChanged)
    // clang-format on

    QGeoCoordinate launchCoordinate(void) const;
    bool homePositionFromVehicle(void) const;
    bool launchTakeoffAtSameLocation(void) const { return _launchTakeoffAtSameLocation; }

    /// Puts the takeoff where a new one starts for its altitude: on the launch position, or at the climb out point away
    /// from it. Does nothing until the launch position is set.
    void placeAtDefaultPosition();

    static bool isTakeoffCommand(MAV_CMD command);
    static bool isVTOLMulticopterTakeoff(Vehicle* vehicle, MAV_CMD command);

    ~TakeoffMissionItem();

    // Overrides from VisualMissionItem
    void setCoordinate(const QGeoCoordinate& coordinate) override;
    bool isTakeoffItem(void) const final { return true; }
    QString commandDescription(void) const final;
    QString commandName(void) const final;
    double specifiedFlightSpeed(void) final { return std::numeric_limits<double>::quiet_NaN(); }
    double specifiedGimbalYaw(void) final { return std::numeric_limits<double>::quiet_NaN(); }
    double specifiedGimbalPitch(void) final { return std::numeric_limits<double>::quiet_NaN(); }

    // Overrides from SimpleMissionItem
    bool load(QTextStream& loadStream) final;
    bool load(const QJsonObject& json, int sequenceNumber, QString& errorString) final;

    // void setDirty(bool dirty) final;

signals:
    void launchCoordinateChanged(const QGeoCoordinate& launchCoordinate);
    void launchTakeoffAtSameLocationChanged(bool launchTakeoffAtSameLocation);
    void homePositionFromVehicleChanged(bool homePositionFromVehicle);

private:
    void _init(bool forLoad);
    void _initLaunchTakeoffAtSameLocation(void);
    void _setLaunchCoordinate(const QGeoCoordinate& launchCoordinate);
    QGeoCoordinate _defaultTakeoffCoordinate(const QGeoCoordinate& launchCoordinate);
    void _setLaunchTakeoffAtSameLocation(bool launchTakeoffAtSameLocation);
    void _followVehicleHomePosition(void);

    MissionSettingsItem* _settingsItem;
    bool _launchTakeoffAtSameLocation = true;
};
