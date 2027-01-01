#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include "FlightPathSegment.h"
#include "TerrainClearance.h"

class Fact;
class MissionController;
class Vehicle;
class VisualMissionItem;

/// The mission of a plan being edited over the terrain below it, and its clearance to that terrain. The one result which
/// the terrain status panel and the map show. Distances and heights are in meters, distances are into the mission.
class TerrainProfile : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
    Q_MOC_INCLUDE("VisualMissionItem.h")

    // clang-format off
    /// false: Clearance means nothing for the vehicle: a rover doesn't fly, and the terrain isn't the bottom for a submarine
    Q_PROPERTY(bool         clearanceSupported READ clearanceSupported NOTIFY profileChanged)
    Q_PROPERTY(bool         loading            READ loading            NOTIFY profileChanged)
    Q_PROPERTY(bool         hasTerrain         READ hasTerrain         NOTIFY profileChanged)
    Q_PROPERTY(double       totalDistance      READ totalDistance      NOTIFY profileChanged)
    Q_PROPERTY(double       minimumClearance   READ minimumClearance   NOTIFY profileChanged)
    Q_PROPERTY(double       missingDistance    READ missingDistance    NOTIFY profileChanged)
    /// The low places and hits, worst first: { hit, begin, end, lowest, lowestDistance, location }
    Q_PROPERTY(QVariantList places             READ places             NOTIFY profileChanged)
    /// Where the terrain is missing: { begin, end }
    Q_PROPERTY(QVariantList missing            READ missing            NOTIFY profileChanged)
    /// The lowest clearance as { lowest, lowestDistance, location }, empty while none is known
    Q_PROPERTY(QVariantMap  lowest             READ lowest             NOTIFY profileChanged)
    /// Low and hit parts of the legs inside surveys and other patterns, as coordinates at their AMSL altitude with an
    /// invalid one between two parts
    Q_PROPERTY(QVariantList patternLowPath     READ patternLowPath     NOTIFY profileChanged)
    Q_PROPERTY(QVariantList patternHitPath     READ patternHitPath     NOTIFY profileChanged)
    /// The items the path goes through: { sequenceNumber, lastSequenceNumber, begin, end, label, patternName, takeoff }
    Q_PROPERTY(QVariantList waypoints          READ waypoints          NOTIFY waypointsChanged)
    // clang-format on

public:
    struct Leg : TerrainClearance::Leg
    {
        QPointer<FlightPathSegment> segment;  ///< null when only the leg's length is known
        const VisualMissionItem* fromItem = nullptr;
        bool insidePattern = false;
        QString location;  ///< "between 5 and 6"
    };

    TerrainProfile(MissionController* missionController, Vehicle* controllerVehicle);

    bool clearanceSupported() const { return _clearanceSupported; }
    bool loading() const { return _loading; }
    bool hasTerrain() const { return _hasTerrain; }
    double totalDistance() const { return _legs.isEmpty() ? 0 : _legs.last().end(); }
    double minimumClearance() const;
    double missingDistance() const { return _result.missingDistance(); }
    QVariantList places() const { return _places; }
    QVariantList missing() const;
    QVariantMap lowest() const;
    QVariantList patternLowPath() const { return _patternLowPath; }
    QVariantList patternHitPath() const { return _patternHitPath; }
    QVariantList waypoints() const { return _waypoints; }

    const QList<Leg>& legs() const { return _legs; }
    const TerrainClearance::Result& result() const { return _result; }

    /// What is `distance` into the mission: { coordinate, flightAlt, terrainAlt, clearance, checked }, empty outside of it.
    /// The coordinate is at the flown altitude. What is unknown is NaN.
    Q_INVOKABLE QVariantMap at(double distance) const;

    /// Low and hit parts of the leg from `fromItem` to the next item, as fractions of its length: { begin, end, hit }
    Q_INVOKABLE QVariantList legStretches(VisualMissionItem* fromItem) const;

signals:
    void profileChanged();
    void waypointsChanged();

private slots:
    void _update();

private:
    void _scheduleUpdate();
    void _addLeg(FlightPathSegment* segment, const VisualMissionItem* fromItem, const VisualMissionItem* toItem, bool returnToHome);
    void _addPatternLegs(VisualMissionItem* item);
    void _appendLeg(Leg leg, FlightPathSegment::SegmentType type, bool checked = true);
    const Leg* _legAt(double distance) const;
    QString _locationAt(double distance) const;
    QString _locationOf(const TerrainClearance::Place& place) const;
    QVariantList _sortedPlaces() const;
    QVariantList _patternPath(TerrainClearance::Level level) const;

    MissionController* const _missionController;
    Vehicle* const _controllerVehicle;
    Fact* const _minimumClearanceFact;
    QTimer _updateTimer;
    bool _clearanceSupported = true;
    bool _loading = false;
    bool _hasTerrain = false;
    QList<Leg> _legs;
    TerrainClearance::Result _result;
    QVariantList _places;
    QVariantList _patternLowPath;
    QVariantList _patternHitPath;
    QVariantList _waypoints;

    static constexpr int kUpdateDelayMsecs = 50;
};
