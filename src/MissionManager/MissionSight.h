#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPointF>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>
#include <QtCore/QtNumeric>
#include <QtPositioning/QGeoCoordinate>
#include <QtQmlIntegration/QtQmlIntegration>

#include "TerrainRequest.h"
#include "TerrainSight.h"

class BackgroundJob;
class MissionController;

/// Which parts of a mission the terrain hides from Home or a point chosen in Plan View.
///
/// TerrainSight has the geometry, and says what the terrain data does not have. Much of that stands close to the
/// observer, so more can be hidden than this tells.
///
/// The flight path follows TerrainProfile::legs(). Return legs of jumps are missing from the profile and count as unchecked.
///
/// Every change of the path or the observer is followed. The work is done on a worker thread, one check at a time: what
/// changes in the meantime is taken up by the next one. If a new result takes longer than a second, the old one is
/// dropped. Nothing is requested, computed or kept while not enabled.
class MissionSight : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_MOC_INCLUDE("MissionController.h")

    // clang-format off
    Q_PROPERTY(MissionController* missionController READ missionController WRITE setMissionController NOTIFY missionControllerChanged)
    Q_PROPERTY(bool               enabled           READ enabled           WRITE setEnabled           NOTIFY enabledChanged)
    Q_PROPERTY(QGeoCoordinate     observer          READ observer          WRITE setObserver          NOTIFY observerChanged)
    Q_PROPERTY(QGeoCoordinate     observerPosition  READ observerPosition                             NOTIFY observerPositionChanged)
    Q_PROPERTY(HomeVisibility     homeVisibility    READ homeVisibility                               NOTIFY resultChanged)
    Q_PROPERTY(double             observerHeight    READ observerHeight    WRITE setObserverHeight    NOTIFY observerHeightChanged)  ///< Of the eyes or the antenna, meters above the terrain

    Q_PROPERTY(bool               useObstacles      READ useObstacles      WRITE setUseObstacles      NOTIFY useObstaclesChanged)
    Q_PROPERTY(QString            obstacleFolder    READ obstacleFolder    WRITE setObstacleFolder    NOTIFY obstacleFolderChanged)

    Q_PROPERTY(Status             status            READ status                                       NOTIFY resultChanged)  ///< Of the results below
    /// Hidden share of the length of the whole mission, NaN unless ready. What could not be checked is not in it.
    Q_PROPERTY(double             hiddenFraction    READ hiddenFraction                               NOTIFY resultChanged)
    Q_PROPERTY(double             hiddenDistance    READ hiddenDistance                               NOTIFY resultChanged)  ///< Meters flown, up and down too
    /// How far the most hidden point is below the lowest altitude in sight, meters. Without the legs that start or end on
    /// the ground, as no altitude of the mission brings those into sight. 0 if nothing else is hidden.
    Q_PROPERTY(double             climbNeeded       READ climbNeeded                                  NOTIFY resultChanged)
    Q_PROPERTY(double             uncheckedFraction READ uncheckedFraction                            NOTIFY resultChanged)  ///< Share whose altitude or terrain is not known, or that a jump flies
    /// Highest of the lowest altitudes in sight at the points that count for climbNeeded, AMSL, NaN if there is none
    Q_PROPERTY(double             maxSightAltitude  READ maxSightAltitude                             NOTIFY resultChanged)
    /// The hidden stretches at their AMSL altitude, with points close enough for straight lines on the map, and an invalid
    /// coordinate between two stretches
    Q_PROPERTY(QVariantList       hiddenPath        READ hiddenPath                                   NOTIFY resultChanged)
    // clang-format on

public:
    explicit MissionSight(QObject* parent = nullptr);
    ~MissionSight() override;

    enum class Status
    {
        Off,        ///< not enabled, or no result yet
        NoMission,  ///< there is no flight path, or no place to look from
        NoTerrain,  ///< nothing could be checked, as the terrain or the altitudes are not known
        TooLarge,   ///< it would take more terrain tiles than TerrainSight::kMaxTiles
        Ready,
    };
    Q_ENUM(Status)

    /// Sight from the pin to the ground at Home.
    enum class HomeVisibility
    {
        Unknown,
        Blocked,
        InSight,
    };
    Q_ENUM(HomeVisibility)

    /// A point of the flight path counts as hidden once it is this far below the lowest altitude in sight. The terrain
    /// data cannot tell less than that.
    static constexpr double kMinHiddenDepthMeters = 1;

    MissionController* missionController() const;

    void setMissionController(MissionController* missionController);

    bool enabled() const { return _enabled; }

    void setEnabled(bool enabled);

    /// An invalid pin follows Home. A valid pin belongs only to the current plan view.
    QGeoCoordinate observer() const { return _observer; }
    void setObserver(const QGeoCoordinate& observer);
    QGeoCoordinate observerPosition() const;
    HomeVisibility homeVisibility() const { return _check.homeVisibility; }

    double observerHeight() const { return _observerHeight; }

    void setObserverHeight(double observerHeight);

    bool useObstacles() const { return _useObstacles; }
    void setUseObstacles(bool enabled);

    QString obstacleFolder() const { return _obstacleFolder; }
    void setObstacleFolder(const QString& folder);

    /// Whether a new result is still to come, as terrain is loading or the check is being computed
    bool busy() const;

    Status status() const { return _check.status; }

    double hiddenFraction() const { return _check.hiddenFraction; }

    double hiddenDistance() const { return _check.hiddenDistance; }

    double climbNeeded() const { return _check.climbNeeded; }

    double uncheckedFraction() const { return _check.uncheckedFraction; }

    double maxSightAltitude() const { return _check.maxSightAltitude; }

    QVariantList hiddenPath() const { return _check.hiddenPath; }

    /// Horizontal distance along the profile and altitude above mean sea level, both in meters.
    /// Floor and ground coincide where the sight line is unknown. NaN separates hidden stretches.
    const QList<QPointF>& floorProfile() const { return _check.floorProfile; }
    const QList<QPointF>& groundProfile() const { return _check.groundProfile; }
    const QList<QPointF>& hiddenProfile() const { return _check.hiddenProfile; }

signals:
    void missionControllerChanged();
    void enabledChanged();
    void observerChanged();
    void observerPositionChanged();
    void observerHeightChanged();
    void useObstaclesChanged();
    void obstacleFolderChanged();
    void resultChanged();

private:
    /// The flight path as points, close enough to each other to check the terrain at each of them
    struct FlightPath
    {
        /// How a point belongs to the path
        struct Link
        {
            double distance = 0;     ///< of the point along the mission in the terrain profile, meters
            bool connected = false;  ///< the path leads to the point from the one before it
            bool grounded = false;   ///< it does so on a leg that starts or ends on the ground
            bool straight = false;   ///< it goes on straight from there, so that a drawing can do without the point

            bool operator==(const Link& other) const = default;
        };

        QGeoCoordinate home;
        QList<QGeoCoordinate> points;  ///< at their AMSL altitude, NaN while it is not known
        QList<Link> links;             ///< one for each point
        double length = 0;             ///< of the mission in the terrain profile, meters
        double unknownLength = 0;      ///< of what has no points: items whose path is not known, and the ways that jumps fly
    };

    /// The result for the path
    struct Check
    {
        Status status = Status::Off;
        HomeVisibility homeVisibility = HomeVisibility::Unknown;
        double hiddenFraction = qQNaN();
        double hiddenDistance = 0;
        double climbNeeded = 0;
        double uncheckedFraction = 0;
        double maxSightAltitude = qQNaN();
        QVariantList hiddenPath = {};
        /// The edges of the shadow and the hidden stretches in the terrain profile
        QList<QPointF> floorProfile = {};
        QList<QPointF> groundProfile = {};
        QList<QPointF> hiddenProfile = {};
    };

    /// Forgets the mission, with all results and all work on it
    void _startOver();
    void _connectProfile();
    void _observerMoved();
    void _missionChanged();
    /// For a change of something else than the mission
    void _checkAgain();
    void _scheduleUpdate();
    void _update();
    void _startCheck();
    void _setCheck(const Check& check);

    FlightPath _readFlightPath() const;

    /// @param floors TerrainSight::sightFloors of the points of the path
    static Check _checkPath(const FlightPath& path, const TerrainSight::TerrainBlock& block, const QList<double>& floors);
    /// Adds the floor and the ground of the profile chart
    static void _addShadow(Check& check, const FlightPath& path, const TerrainSight::TerrainBlock& block, const QList<double>& floors);

    QPointer<MissionController> _missionController;
    bool _enabled = false;
    QGeoCoordinate _observer;
    quint64 _observerRevision = 0;  ///< invalidates an in-flight check of the line back to Home
    double _observerHeight = 2;
    bool _useObstacles = false;
    QString _obstacleFolder;

    FlightPath _flightPath;
    bool _flightPathStale = true;     ///< the mission has changed since _flightPath was read
    bool _checkStale = true;          ///< something has changed since the check was started
    bool _updateScheduled = false;
    bool _waitingForProfile = false;  ///< the profile still holds the previous plan
    TerrainRequest _checkRequest;
    QPointer<BackgroundJob> _checkJob;
    Check _check;
    QTimer _oldResultTimer{this};  ///< runs while _check is from before the last change
};
