#pragma once

#include <QtCore/QList>
#include <QtGui/QPolygonF>

#include "SettingsFact.h"
#include "TransectStyleComplexItem.h"

class PlanMasterController;
class QPainterPath;

class SurveyComplexItem : public TransectStyleComplexItem
{
    Q_OBJECT

public:
    /// @param flyView true: Created for use in the Fly View, false: Created for use in the Plan View
    /// @param kmlOrShpFile Polygon comes from this file, empty for default polygon
    SurveyComplexItem(PlanMasterController* masterController, bool flyView, const QString& kmlOrShpFile);

    // clang-format off
    Q_PROPERTY(Fact* gridAngle             READ gridAngle             CONSTANT)
    Q_PROPERTY(Fact* flyAlternateTransects READ flyAlternateTransects CONSTANT)
    Q_PROPERTY(Fact* splitConcavePolygons  READ splitConcavePolygons  CONSTANT)

    Q_PROPERTY(QGeoCoordinate centerCoordinate READ centerCoordinate WRITE setCenterCoordinate)
    Q_PROPERTY(QString        obstacleError    READ obstacleError    NOTIFY obstacleErrorChanged)
    // clang-format on

    Fact* gridAngle(void) { return &_gridAngleFact; }
    Fact* flyAlternateTransects(void) { return &_flyAlternateTransectsFact; }
    Fact* splitConcavePolygons(void) { return &_splitConcavePolygonsFact; }

    QString obstacleError() const { return _obstacleError; }

    Q_INVOKABLE void rotateEntryPoint(void);

    // Overrides from ComplexMissionItem
    QString patternName(void) const final { return tr(canonicalName); }
    void applyPreviousAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrame prevAltFrame, double prevAltitude) final;
    bool load(const QJsonObject& complexObject, int sequenceNumber, QString& errorString) final;

    QString geoMapVisualQML(void) const final { return QStringLiteral("GeoMapTransectStyleVisuals.qml"); }

    QString presetsSettingsGroup(void) { return settingsGroup; }
    void savePreset(const QString& name);
    void loadPreset(const QString& name);
    bool isSurveyItem(void) const final { return true; }
    QGeoCoordinate centerCoordinate(void) const { return _surveyAreaPolygon.center(); }
    void setCenterCoordinate(const QGeoCoordinate& coordinate) { _surveyAreaPolygon.setCenter(coordinate); }

    // Overrides from TransectStyleComplexItem
    void save(QJsonArray& planItems) final;
    bool specifiesCoordinate(void) const final { return true; }
    double timeBetweenShots(void) final;

    // Overrides from VisualMissionionItem
    QString commandDescription(void) const final { return tr("Survey"); }
    QString commandName(void) const final { return tr("Survey"); }
    QString abbreviation(void) const final { return tr("S"); }
    ReadyForSaveState readyForSaveState(void) const final;
    double additionalTimeDelay(void) const final;

    // Must match json spec for GridEntryLocation
    enum EntryLocation
    {
        EntryLocationFirst,
        EntryLocationTopLeft = EntryLocationFirst,
        EntryLocationTopRight,
        EntryLocationBottomLeft,
        EntryLocationBottomRight,
        EntryLocationLast = EntryLocationBottomRight
    };

    static constexpr const char* canonicalName = QT_TR_NOOP("Survey");

    static constexpr const char* jsonComplexItemTypeValue = "survey";
    static constexpr const char* jsonV3ComplexItemTypeValue = "survey";

    static constexpr const char* settingsGroup = "Survey";
    static constexpr const char* gridAngleName = "GridAngle";
    static constexpr const char* gridEntryLocationName = "GridEntryLocation";
    static constexpr const char* flyAlternateTransectsName = "FlyAlternateTransects";
    static constexpr const char* splitConcavePolygonsName = "SplitConcavePolygons";

signals:
    void refly90DegreesChanged(bool refly90Degrees);
    void obstacleErrorChanged();

protected:
    bool _useConditionGate() const final { return !_obstacleAvoidanceActive; }

private slots:
    void _updateWizardMode(void);
    void _updateObstacleConnections();
    void _obstaclesChanged();

    // Overrides from TransectStyleComplexItem
    void _rebuildTransectsPhase1(void) final;
    void _recalcCameraShots(void) final;

private:
    enum CameraTriggerCode
    {
        CameraTriggerNone,
        CameraTriggerOn,
        CameraTriggerOff,
        CameraTriggerHoverAndCapture
    };

    QPointF _rotatePoint(const QPointF& point, const QPointF& origin, double angle);
    void _intersectLinesWithPolygon(const QList<QLineF>& lineList, const QPolygonF& polygon, QList<QList<QLineF>>& resultLineGroups);
    double _clampGridAngle90(double gridAngle);
    bool _hasTurnaround(void) const;
    bool _loadV3(const QJsonObject& complexObject, int sequenceNumber, QString& errorString);
    bool _loadV4V5(const QJsonObject& complexObject, int sequenceNumber, QString& errorString, int version, bool forPresets);
    void _saveCommon(QJsonObject& complexObject);
    void _rebuildTransectsPhase1WorkerSinglePolygon(bool refly);
    void _avoidObstacles();
    QPainterPath _exclusionAreas(const QGeoCoordinate& origin) const;
    bool _hasExclusionFences() const;
    /// Hover and capture takes an image at the survey entry, exit and each interior hover point
    static bool _isHoverImageCoord(const CoordInfo_t& coordInfo);
    /// The survey area, the area flown with its turnarounds and the exclusions with their clearance, in meters from the
    /// first survey vertex. false: The survey is not routed around exclusion fences.
    bool _obstacleAreas(QPainterPath& surveyArea, QPainterPath& flightArea, QPainterPath& obstacles) const;
    /// The parts of the exclusions, with their clearance, which the survey would otherwise fly through
    QList<QPolygonF> _obstaclesInReach() const;

    QMap<QString, FactMetaData*> _metaDataMap;

    SettingsFact _gridAngleFact;
    SettingsFact _flyAlternateTransectsFact;
    SettingsFact _splitConcavePolygonsFact;
    int _entryPoint;
    QList<QMetaObject::Connection> _obstacleConnections;
    QString _obstacleError;
    bool _obstacleAvoidanceActive = false;
    double _detourDistance = 0;              ///< Distance flown around exclusion fences between transects, with the camera off
    QList<QPolygonF> _obstaclesInReachSeen;  ///< The exclusions reaching the survey when its fences last changed or it was last routed

    static constexpr const char* _jsonGridAngleKey = "angle";
    static constexpr const char* _jsonEntryPointKey = "entryLocation";

    static constexpr const char* _jsonV3GridObjectKey = "grid";
    static constexpr const char* _jsonV3GridAltitudeKey = "altitude";
    static constexpr const char* _jsonV3GridAltitudeRelativeKey = "relativeAltitude";
    static constexpr const char* _jsonV3GridAngleKey = "angle";
    static constexpr const char* _jsonV3GridSpacingKey = "spacing";
    static constexpr const char* _jsonV3EntryPointKey = "entryLocation";
    static constexpr const char* _jsonV3TurnaroundDistKey = "turnAroundDistance";
    static constexpr const char* _jsonV3CameraTriggerDistanceKey = "cameraTriggerDistance";
    static constexpr const char* _jsonV3CameraTriggerInTurnaroundKey = "cameraTriggerInTurnaround";
    static constexpr const char* _jsonV3HoverAndCaptureKey = "hoverAndCapture";
    static constexpr const char* _jsonV3GroundResolutionKey = "groundResolution";
    static constexpr const char* _jsonV3FrontalOverlapKey = "imageFrontalOverlap";
    static constexpr const char* _jsonV3SideOverlapKey = "imageSideOverlap";
    static constexpr const char* _jsonV3CameraSensorWidthKey = "sensorWidth";
    static constexpr const char* _jsonV3CameraSensorHeightKey = "sensorHeight";
    static constexpr const char* _jsonV3CameraResolutionWidthKey = "resolutionWidth";
    static constexpr const char* _jsonV3CameraResolutionHeightKey = "resolutionHeight";
    static constexpr const char* _jsonV3CameraFocalLengthKey = "focalLength";
    static constexpr const char* _jsonV3CameraMinTriggerIntervalKey = "minTriggerInterval";
    static constexpr const char* _jsonV3CameraObjectKey = "camera";
    static constexpr const char* _jsonV3CameraNameKey = "name";
    static constexpr const char* _jsonV3ManualGridKey = "manualGrid";
    static constexpr const char* _jsonV3CameraOrientationLandscapeKey = "orientationLandscape";
    static constexpr const char* _jsonV3FixedValueIsAltitudeKey = "fixedValueIsAltitude";
    static constexpr const char* _jsonV3Refly90DegreesKey = "refly90Degrees";
    static constexpr const char* _jsonFlyAlternateTransectsKey = "flyAlternateTransects";
    static constexpr const char* _jsonSplitConcavePolygonsKey = "splitConcavePolygons";
};
