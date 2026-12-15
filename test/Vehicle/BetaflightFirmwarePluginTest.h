#pragma once

#include "BaseClasses/VehicleTest.h"

class BetaflightFirmwarePlugin;
class QGeoCoordinate;

class BetaflightFirmwarePluginTest : public VehicleTestBetaflight
{
    Q_OBJECT

protected slots:
    void init() override;

private slots:
    void _pluginSelectedForBetaflight();
    void _flightModesUseBetaflightNames();
    void _setFlightModeSendsCustomMode();
    void _startMissionArmsThenSendsMissionStart();
    void _takeoffArmsThenSendsAmslAltitude();
    void _parameterMetaDataLoaded();
    void _parameterChangeIsSaved();
    void _parameterChangeWhileArmedIsSavedOnDisarm();
    void _parameterChangesDuringSaveAreSaved();
    void _failedParameterSaveIsRetriedAfterDisarm();
    void _actionFlightModes();
    void _setUnknownFlightModeFails();
    void _guidedModeFollowsFlightMode();
    void _pauseSendsPauseContinue();
    void _rtlAndLandSetFlightMode();
    void _gotoSendsRepositionAtVehicleAltitude();
    void _changeAltitudeSendsRepositionAtCurrentPosition();
    void _changeGroundSpeedSendsChangeSpeed();
    void _speedLimitComesFromApMaxVel();
    void _supportedMissionCommands();
    void _supportedVehicleClasses();

private:
    void _flushCommandQueue();
    void _setParameter(const QString& name, int value);
    void _verifyReposition(const QGeoCoordinate& coordinate, double amslAltitude);
    BetaflightFirmwarePlugin* _plugin() const;
};
