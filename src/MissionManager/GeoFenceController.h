#pragma once

#include <QtPositioning/QGeoCoordinate>
#include <QtQmlIntegration/QtQmlIntegration>

#include "PlanElementController.h"
#include "QmlObjectListModel.h"
#include "Fact.h"

class GeoFenceManager;
class QGCFenceCircle;
class QGCFencePolygon;
class Vehicle;

class GeoFenceController : public PlanElementController
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
    Q_MOC_INCLUDE("QGCFencePolygon.h")
    Q_MOC_INCLUDE("QGCFenceCircle.h")

public:
    GeoFenceController(PlanMasterController* masterController, QObject* parent = nullptr);
    ~GeoFenceController();

    Q_PROPERTY(QmlObjectListModel*  polygons                READ polygons                                           CONSTANT)
    Q_PROPERTY(QmlObjectListModel*  circles                 READ circles                                            CONSTANT)
    Q_PROPERTY(QGeoCoordinate       breachReturnPoint       READ breachReturnPoint      WRITE setBreachReturnPoint  NOTIFY breachReturnPointChanged)
    Q_PROPERTY(bool breachReturnSupported READ breachReturnSupported NOTIFY breachReturnSupportedChanged)

    // Radius of the "paramCircularFence" which is called the "Geofence Failsafe" in PX4 and the "Circular Geofence" on ArduPilot
    Q_PROPERTY(double               paramCircularFence      READ paramCircularFence                                 NOTIFY paramCircularFenceChanged)

    /// true: firmware supports circles centered on the vehicle home position
    Q_PROPERTY(bool homeCircleSupported READ homeCircleSupported NOTIFY homeCircleSupportedChanged)

    /// true: at least one circle is centered on the vehicle home position
    Q_PROPERTY(bool hasHomeCircle READ hasHomeCircle NOTIFY hasHomeCircleChanged)

    /// true: firmware supports per-area breach actions (MAV_CMD_NAV_SET_FENCE_ACTION)
    Q_PROPERTY(bool breachActionsSupported READ breachActionsSupported NOTIFY breachActionsSupportedChanged)

    /// Breach actions the firmware supports, as a list of { value: MAV_FENCE_ACTION, text: name }
    Q_PROPERTY(QVariantList breachActionChoices READ breachActionChoices NOTIFY breachActionsSupportedChanged)

    /// true: at least one polygon or circle has breach actions
    Q_PROPERTY(bool hasBreachActions READ hasBreachActions NOTIFY hasBreachActionsChanged)

    /// Display name of a MAV_FENCE_ACTION value
    Q_INVOKABLE QString breachActionName(int action) const;

    /// Names of breach actions in the order they are tried, e.g. "RTL > Land"
    Q_INVOKABLE QString breachActionsDescription(const QList<int>& actions) const;

    /// Add a new inclusion polygon to the fence
    ///     @param topLeft: Top left coordinate or map viewport
    ///     @param bottomRight: Bottom right left coordinate or map viewport
    Q_INVOKABLE void addInclusionPolygon(QGeoCoordinate topLeft, QGeoCoordinate bottomRight);

    /// Add a new inclusion circle to the fence
    ///     @param topLeft: Top left coordinate or map viewport
    ///     @param bottomRight: Bottom right left coordinate or map viewport
    Q_INVOKABLE void addInclusionCircle(QGeoCoordinate topLeft, QGeoCoordinate bottomRight);

    /// Deletes the specified polygon from the polygon list
    ///     @param index: Index of polygon to delete
    Q_INVOKABLE void deletePolygon(int index);

    /// Deletes the specified circle from the circle list
    ///     @param index: Index of circle to delete
    Q_INVOKABLE void deleteCircle(int index);

    /// Clears the interactive bit from all fence items
    Q_INVOKABLE void clearAllInteractive(void);

    double  paramCircularFence  (void);
    bool homeCircleSupported(void) const;
    bool hasHomeCircle(void) const;

    /// A polygon is being traced on the map: tracing starts by clearing it, so the fence is incomplete until it ends
    bool polygonTraceInProgress(void) const;

    /// The vehicle flies to the breach return point, see FirmwarePlugin::supportsFenceBreachReturnPoint
    bool breachReturnSupported(void) const;
    bool breachActionsSupported(void) const;
    QVariantList breachActionChoices(void) const;
    bool hasBreachActions(void) const;
    /// true: every breach action in the fence is one the firmware supports
    bool breachActionsUploadable(void) const;

    // Overrides from PlanElementController
    bool supported                  (void) const final;
    void start                      (bool flyView) final;
    void save                       (QJsonObject& json) final;
    bool load                       (const QJsonObject& json, QString& errorString) final;
    void loadFromVehicle            (void) final;
    void sendToVehicle              (void) final;
    void removeAll                  (void) final;
    void removeAllFromVehicle       (void) final;
    bool syncInProgress             (void) const final;
    bool dirty                      (void) const final;
    void setDirty                   (bool dirty) final;
    bool containsItems              (void) const final;
    bool showPlanFromManagerVehicle (void) final;

    QmlObjectListModel* polygons                (void) { return &_polygons; }
    QmlObjectListModel* circles                 (void) { return &_circles; }
    QGeoCoordinate      breachReturnPoint       (void) const { return _breachReturnPoint; }

    void setBreachReturnPoint   (const QGeoCoordinate& breachReturnPoint);
    bool isEmpty                (void) const;

signals:
    void breachReturnPointChanged       (QGeoCoordinate breachReturnPoint);
    void editorQmlChanged               (QString editorQml);
    void loadComplete                   (void);
    void paramCircularFenceChanged      (void);
    void homeCircleSupportedChanged(void);
    void hasHomeCircleChanged(void);
    void breachReturnSupportedChanged(void);
    void breachActionsSupportedChanged(void);
    void hasBreachActionsChanged(void);

private slots:
    void _fenceListDirtyChanged     (bool dirty);
    void _setDirty                  (void);
    void _setFenceFromManager       (const QList<QGCFencePolygon>& polygons, const QList<QGCFenceCircle>&  circles);
    void _setReturnPointFromManager (QGeoCoordinate breachReturnPoint);
    void _managerLoadComplete       (void);
    void _managerSendComplete       (bool error);
    void _managerRemoveAllComplete  (bool error);
    void _parametersReady           (void);
    void _managerVehicleChanged      (Vehicle* managerVehicle);
    void _updateHomeCircleCenters(void);

private:
    void _init(void);
    void _appendCircle(QGCFenceCircle* circle);
    void _appendPolygon(QGCFencePolygon* polygon);
    QList<int> _supportedBreachActions(void) const;

    Vehicle*            _managerVehicle =               nullptr;
    GeoFenceManager*    _geoFenceManager =              nullptr;
    bool                _dirty =                        false;
    QmlObjectListModel  _polygons;
    QmlObjectListModel  _circles;
    QGeoCoordinate      _breachReturnPoint;
    Fact                _breachReturnAltitudeFact;
    double              _breachReturnDefaultAltitude =  qQNaN();
    bool                _itemsRequested =               false;

    Fact*               _px4ParamCircularFenceFact =        nullptr;
    Fact*               _apmParamCircularFenceRadiusFact =  nullptr;
    Fact*               _apmParamCircularFenceEnabledFact = nullptr;
    Fact*               _apmParamCircularFenceTypeFact =    nullptr;

    static QMap<QString, FactMetaData*> _metaDataMap;

    static constexpr int _jsonCurrentVersion = 2;

    static constexpr const char* _jsonFileTypeValue =        "GeoFence";
    static constexpr const char* _jsonBreachReturnKey =      "breachReturn";
    static constexpr const char* _jsonPolygonsKey =          "polygons";
    static constexpr const char* _jsonCirclesKey =           "circles";

    static constexpr const char* _breachReturnAltitudeFactName = "Altitude";

    static constexpr const char* _px4ParamCircularFence =    "GF_MAX_HOR_DIST";
    static constexpr const char* _apmParamCircularFenceRadius =    "FENCE_RADIUS";
    static constexpr const char* _apmParamCircularFenceEnabled =    "FENCE_ENABLE";
    static constexpr const char* _apmParamCircularFenceType =    "FENCE_TYPE";
};
