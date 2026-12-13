#pragma once

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtPositioning/QGeoCoordinate>

class Fact;
class PositionManager;
class TerrainQueryCoordinator;
class Vehicle;

/// Coordinates manual and automatic home commands for one vehicle.
class HomePositionCoordinator : public QObject
{
    Q_OBJECT

public:
    /// A null position source disables automatic updates for disconnected vehicles.
    HomePositionCoordinator(Vehicle& vehicle, TerrainQueryCoordinator& terrain, PositionManager* positions);

    void setHome(const QGeoCoordinate& coord);

private:
    enum class Wait
    {
        None,
        Capabilities,
        Home,
    };

    struct GcsUpdate
    {
        Wait wait = Wait::None;
        QGeoCoordinate sentPosition{};
        bool sentBeforeHome = false;
    };

    void _sendPendingManualHome();
    void _updateFromGcs();
    void _resumeUpdate();
    void _commandResult(quint32 vehicleId, int componentId, int command, int result, int failureCode);
    void _sendHome(const QGeoCoordinate& coord, float altitudeAMSL, bool showError);

    Vehicle& _vehicle;
    TerrainQueryCoordinator& _terrain;
    QPointer<PositionManager> _positions;
    QPointer<Fact> _automaticUpdates;
    QGeoCoordinate _pendingManualHome;
    GcsUpdate _update;
};
