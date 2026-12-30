#pragma once

#include <QtCore/QHash>
#include <QtCore/QPair>
#include <QtCore/QVariant>
#include <QtCore/QVariantList>
#include <QtGraphs/QXYSeries>
#include <QtQmlIntegration/qqmlintegration.h>
#include <QtQuick/QQuickItem>

class MissionController;
class QmlObjectListModel;
class FlightPathSegment;
class VisualMissionItem;

Q_MOC_INCLUDE("MissionController.h")

class TerrainProfile : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT

public:
    TerrainProfile(QQuickItem* parent = nullptr);

    // clang-format off
    Q_PROPERTY(double             visibleWidth      READ   visibleWidth      WRITE setVisibleWidth      NOTIFY visibleWidthChanged)
    Q_PROPERTY(MissionController* missionController READ   missionController WRITE setMissionController NOTIFY missionControllerChanged)
    Q_PROPERTY(QVariantList       chartPins         READ   chartPins                                              NOTIFY chartPinsChanged)
    Q_PROPERTY(double             pixelsPerMeter    MEMBER _pixelsPerMeter                              NOTIFY pixelsPerMeterChanged)
    Q_PROPERTY(double             minAMSLAlt        MEMBER _minAMSLAlt                                  NOTIFY minAMSLAltChanged)
    Q_PROPERTY(double             maxAMSLAlt        MEMBER _maxAMSLAlt                                  NOTIFY maxAMSLAltChanged)
    Q_PROPERTY(double             horizontalScale   MEMBER _horizontalScale)
    Q_PROPERTY(double             verticalScale     MEMBER _verticalScale)
    // clang-format on

    MissionController* missionController(void) { return _missionController; }
    double visibleWidth(void) const { return _visibleWidth; }

    /// One entry per pass of every flown item, so DO_JUMP loops repeat their markers along the
    /// distance axis. Each entry is a QVariantMap with "item" (VisualMissionItem*) and "distance"
    /// (m along the profile axis). Rebuilt by updateSeries.
    QVariantList chartPins(void) const { return _chartPins; }

    void setMissionController(MissionController* missionController);
    void setVisibleWidth(double visibleWidth);

    /// Populates the given series with terrain/flight profile data.
    /// Call this from QML when profileChanged is emitted.
    Q_INVOKABLE void updateSeries(QXYSeries* terrainSeries, QXYSeries* flightSeries, QXYSeries* missingSeries, QXYSeries* collisionSeries);

    // Override from QQmlParserStatus
    void componentComplete(void) final;

signals:
    void missionControllerChanged(void);
    void visibleWidthChanged(void);
    void chartPinsChanged(void);
    void pixelsPerMeterChanged(void);
    void minAMSLAltChanged(void);
    void maxAMSLAltChanged(void);
    void profileChanged(void);
    void _updateSignal(void);

private slots:
    void _newVisualItems(void);
    void _updateProfile(void);
    void _clearChartPins(void);

private:
    void _updateSegmentCounts(FlightPathSegment* segment, int& cFlightProfileSegments, int& cTerrainPoints, int& cMissingTerrainSegments, int& cTerrainCollisionSegments,
                              double& minProfileHeight, double& maxProfileHeight);
    double _addJumpLegPoints(VisualMissionItem* fromItem, VisualMissionItem* toItem, int fromIndex, int toIndex, double currentDistance, QList<QPointF>& terrainPoints,
                             QList<QPointF>& flightPoints, QList<QPointF>& missingPoints, QList<QPointF>& collisionPoints);
    FlightPathSegment* _jumpLegSegment(VisualMissionItem* fromItem, VisualMissionItem* toItem, int fromIndex, int toIndex);
    void _addTerrainPoints(FlightPathSegment* segment, double currentDistance, QList<QPointF>& points);
    void _addFlightPoints(FlightPathSegment* segment, double currentDistance, QList<QPointF>& points);
    void _addFlightAltitudePoints(FlightPathSegment* segment, double currentDistance, QList<QPointF>& points);
    void _addTerrainFrameAltitudePoints(FlightPathSegment* segment, double currentDistance, QList<QPointF>& points);
    void _addMissingPoints(FlightPathSegment* segment, double currentDistance, QList<QPointF>& points);
    void _addCollisionPoints(FlightPathSegment* segment, double currentDistance, QList<QPointF>& points);
    bool _shouldAddFlightProfileSegment(FlightPathSegment* segment);
    bool _shouldAddMissingTerrainSegment(FlightPathSegment* segment);

    MissionController* _missionController = nullptr;
    QmlObjectListModel* _visualItems = nullptr;
    QVariantList _chartPins;
    QHash<QPair<int, int>, FlightPathSegment*> _jumpLegSegments;
    double _visibleWidth = 0;
    double _pixelsPerMeter = 0;
    double _minAMSLAlt = 0;
    double _maxAMSLAlt = 0;
    double _horizontalScale = 1;
    double _verticalScale = 1;

    Q_DISABLE_COPY(TerrainProfile)
};
