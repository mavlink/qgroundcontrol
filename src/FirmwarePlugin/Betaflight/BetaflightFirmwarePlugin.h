#pragma once

#include <QtCore/QLoggingCategory>

#include "BetaflightCustomMode.h"
#include "FirmwarePlugin.h"

Q_DECLARE_LOGGING_CATEGORY(BetaflightFirmwarePluginLog)

class BetaflightFirmwarePlugin : public FirmwarePlugin
{
    Q_OBJECT

public:
    explicit BetaflightFirmwarePlugin(QObject* parent = nullptr);

    AutoPilotPlugin* autopilotPlugin(Vehicle* vehicle) const override;
    void initializeVehicle(Vehicle* vehicle) override;
    bool isCapable(const Vehicle* vehicle, FirmwareCapabilities capabilities) const override;

    QStringList flightModes(Vehicle* vehicle) const override;
    bool setFlightMode(const QString& flightMode, uint8_t* base_mode, uint32_t* custom_mode) const override;

    bool MAV_CMD_DO_SET_MODE_is_supported() const override { return true; }

    bool supportsVirtualJoystickAutoCenterThrottle() const override { return false; }

    void updateAvailableFlightModes(FlightModeList& flightModeList) override;

    QString pauseFlightMode() const override { return _modeName(BetaflightCustomMode::Guided); }

    QString missionFlightMode() const override { return _modeName(BetaflightCustomMode::Autopilot); }

    QString rtlFlightMode() const override { return _modeName(BetaflightCustomMode::Rtl); }

    QString landFlightMode() const override { return _modeName(BetaflightCustomMode::Land); }

    QString takeOffFlightMode() const override { return _modeName(BetaflightCustomMode::Takeoff); }

    QString stabilizedFlightMode() const override { return _modeName(BetaflightCustomMode::Angle); }

    QString takeControlFlightMode() const override { return _modeName(BetaflightCustomMode::PosHold); }

    QString gotoFlightMode() const override { return _modeName(BetaflightCustomMode::Guided); }

    bool isGuidedMode(const Vehicle* vehicle) const override;

    void setGuidedMode(Vehicle* vehicle, bool guidedMode) const override;
    void pauseVehicle(Vehicle* vehicle) const override;
    void guidedModeRTL(Vehicle* vehicle, bool smartRTL) const override;
    void guidedModeLand(Vehicle* vehicle) const override;
    void guidedModeTakeoff(Vehicle* vehicle, double takeoffAltRel) const override;
    bool guidedModeGotoLocation(Vehicle* vehicle, const QGeoCoordinate& gotoCoord,
                                double forwardFlightLoiterRadius = 0.0) const override;
    void guidedModeChangeAltitude(Vehicle* vehicle, double altitudeChange, bool pauseVehicle) override;
    void guidedModeChangeGroundSpeedMetersSecond(Vehicle* vehicle, double groundspeed) const override;
    void startMission(Vehicle* vehicle) const override;

    double maximumHorizontalSpeedMultirotorMetersSecond(Vehicle* vehicle) const override;
    bool mulirotorSpeedLimitsAvailable(Vehicle* vehicle) const override;

    QList<MAV_CMD> supportedMissionCommands(QGCMAVLinkTypes::VehicleClass_t vehicleClass) const override;

    QString missionCommandOverrides(QGCMAVLinkTypes::VehicleClass_t /*vehicleClass*/) const override
    {
        return QString();
    }

protected:
    QString _internalParameterMetaDataFile(const Vehicle* vehicle) const override;

    MAV_AUTOPILOT _autopilotType() const override { return MAV_AUTOPILOT_BETAFLIGHT; }

    ParameterMetaData* _createParameterMetaData() override;

private:
    QString _modeName(BetaflightCustomMode mode) const;
    static void _sendReposition(Vehicle* vehicle, double latitude, double longitude, float amslAltitude);
};

class BetaflightFirmwarePluginInstanceData : public FirmwarePluginInstanceData
{
    Q_OBJECT

public:
    explicit BetaflightFirmwarePluginInstanceData(Vehicle* vehicle);

private:
    void _pendingWritesChanged(bool pendingWrites);
    void _armedChanged(bool armed);
    void _save();

    Vehicle* _vehicle = nullptr;
    bool _saveWhenDisarmed = false;
};
