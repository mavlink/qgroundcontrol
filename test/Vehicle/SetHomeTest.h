#pragma once

#include <QtPositioning/QGeoCoordinate>

#include "BaseClasses/VehicleTestManualConnect.h"

/// Verifies the location and heading sent by "Set Home Here" and automatic GCS home updates.
class SetHomeTest : public VehicleTestManualConnect
{
    Q_OBJECT

public:
    explicit SetHomeTest(QObject* parent = nullptr)
        : VehicleTestManualConnect(parent)
    {
        setShareVehicle();
    }

private slots:
    void _setHomeHereSendsCommandInt();
    void _setHomeHereReplacesPendingTerrainQuery();
    void _manualHomeWaitsForCommand_data();
    void _manualHomeWaitsForCommand();
    void _manualHomeInvalidTerrain_data();
    void _manualHomeInvalidTerrain();
    void _independentHomeUpdates();
    void _gcsPositionUpdate_data();
    void _gcsPositionUpdate();
    void _gcsFixBeforeVehicle_data();
    void _gcsFixBeforeVehicle();
    void _earlyHomeCommand_data();
    void _earlyHomeCommand();
    void _deferredHomeUpdate_data();
    void _deferredHomeUpdate();

private:
    void _ignoreRemoteIdAltitudeWarning();
    /// Waits for a DO_SET_HOME COMMAND_INT and checks its frame and location
    void _verifySetHomeCommandInt(const QGeoCoordinate& coord, double amslAltitude);
    void _verifySetHomeCommandInt(MockLink* link, const QGeoCoordinate& coord, double amslAltitude);
    void _verifySetHomeCommandLong(const QGeoCoordinate& coord, double amslAltitude);
};
