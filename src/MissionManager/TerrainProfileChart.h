#pragma once

#include <QtCore/QList>
#include <QtCore/QPointer>
#include <QtGui/QColor>
#include <QtQmlIntegration/qqmlintegration.h>
#include <QtQuick/QQuickPaintedItem>

#include "MissionSight.h"
#include "TerrainClearance.h"
#include "TerrainProfile.h"

/// Draws a TerrainProfile without its axis labels, either as the clearance to the terrain or as the altitudes of path and
/// terrain. Distances and heights are in meters.
class TerrainProfileChart : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT

    // clang-format off
    Q_PROPERTY(TerrainProfile* terrainProfile   READ terrainProfile WRITE setTerrainProfile  NOTIFY terrainProfileChanged)
    Q_PROPERTY(MissionSight*   missionSight     READ missionSight   WRITE setMissionSight    NOTIFY missionSightChanged)
    Q_PROPERTY(bool            showAltitudes    MEMBER _showAltitudes                        NOTIFY viewChanged)
    Q_PROPERTY(bool            showMinimumLine  MEMBER _showMinimumLine                      NOTIFY viewChanged)
    Q_PROPERTY(double          viewBegin        MEMBER _viewBegin                            NOTIFY viewChanged)  ///< distance at the left edge
    Q_PROPERTY(double          viewEnd          MEMBER _viewEnd                              NOTIFY viewChanged)  ///< distance at the right edge
    Q_PROPERTY(QList<double>   gridValues       MEMBER _gridValues                           NOTIFY viewChanged)
    Q_PROPERTY(double          minimumValue     READ minimumValue                            NOTIFY valueRangeChanged)  ///< at the bottom edge
    Q_PROPERTY(double          maximumValue     READ maximumValue                            NOTIFY valueRangeChanged)  ///< at the top edge

    Q_PROPERTY(QColor          sightColor       MEMBER _sightColor                           NOTIFY styleChanged)
    Q_PROPERTY(QColor          pathColor        MEMBER _pathColor                            NOTIFY styleChanged)
    Q_PROPERTY(QColor          uncheckedColor   MEMBER _uncheckedColor                       NOTIFY styleChanged)
    Q_PROPERTY(QColor          lowColor         MEMBER _lowColor                             NOTIFY styleChanged)
    Q_PROPERTY(QColor          hitColor         MEMBER _hitColor                             NOTIFY styleChanged)
    Q_PROPERTY(QColor          groundColor      MEMBER _groundColor                          NOTIFY styleChanged)
    Q_PROPERTY(QColor          gridColor        MEMBER _gridColor                            NOTIFY styleChanged)
    Q_PROPERTY(QColor          minimumLineColor MEMBER _minimumLineColor                     NOTIFY styleChanged)
    Q_PROPERTY(double          lineWidth        MEMBER _lineWidth                            NOTIFY styleChanged)
    // clang-format on

public:
    explicit TerrainProfileChart(QQuickItem* parent = nullptr);

    TerrainProfile* terrainProfile() const { return _terrainProfile; }
    void setTerrainProfile(TerrainProfile* terrainProfile);
    MissionSight* missionSight() const { return _missionSight; }
    void setMissionSight(MissionSight* missionSight);

    double minimumValue() const { return _minimumValue; }
    double maximumValue() const { return _maximumValue; }

    void paint(QPainter* painter) override;

signals:
    void terrainProfileChanged();
    void missionSightChanged();
    void viewChanged();
    void valueRangeChanged();
    void styleChanged();

private:
    void _updateScale();
    double _xOf(double distance) const;
    double _yOf(double value) const;
    double _valueOf(const TerrainClearance::Sample& sample) const { return _showAltitudes ? sample.flightAlt : sample.clearance(); }

    QRectF _rectOf(const TerrainClearance::Range& range, double minimumWidth) const;
    /// `value` along the mission, broken where it is unknown
    template <typename Value>
    QList<QPolygonF> _linesOf(Value value) const;
    void _paintSight(QPainter* painter) const;
    void _paintGround(QPainter* painter) const;
    void _paintMissing(QPainter* painter) const;
    void _paintPath(QPainter* painter) const;
    void _paintOffScale(QPainter* painter, const QList<QPolygonF>& lines) const;

    QPointer<TerrainProfile> _terrainProfile;
    QPointer<MissionSight> _missionSight;
    bool _showAltitudes = false;
    bool _showMinimumLine = true;
    double _viewBegin = 0;
    double _viewEnd = 0;
    double _minimumValue = 0;
    double _maximumValue = 1;
    QList<double> _gridValues;
    QColor _sightColor;
    QColor _pathColor;
    QColor _uncheckedColor;
    QColor _lowColor;
    QColor _hitColor;
    QColor _groundColor;
    QColor _gridColor;
    QColor _minimumLineColor;
    double _lineWidth = 2;
};
