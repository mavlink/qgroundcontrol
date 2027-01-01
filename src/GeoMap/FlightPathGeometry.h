/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include <utility>

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QVariant>
#include <QtCore/qnumeric.h>
#include <QtGui/QVector3D>
#include <QtPositioning/QGeoCoordinate>
#include <QtQmlIntegration/qqmlintegration.h>
#include <QtQuick3D/QQuick3DGeometry>

class GeoScene;

Q_MOC_INCLUDE("GeoScene.h")

/// Flight-path trail ribbon for the GeoMap 3D scene: a triangle strip along
/// the vehicle's trajectory, depth-tested against terrain (hills hide it).
/// Each trail point yields two centerline vertices carrying the unit 3D
/// directions of the segments into and out of the point (normal and tangent
/// slots; the same at an end of a line), a side flag (texcoord0.x, -1 left /
/// +1 right, 0 for a pair without width at a break in the path) and a
/// highlight (texcoord0.y: 0, or 1 or 2 for the fragment shader's first or
/// second highlight color); the ribbon has zero width until a vertex shader expands each
/// vertex across the view (billboarding), keeping the width constant in
/// screen pixels for any segment orientation, including straight vertical
/// climbs, and through a bend as it is seen.
///
/// Positions are scene-unit offsets relative to anchorCoordinate (the first
/// path point, or anchorOverride), so the buffer is immune to scene-origin
/// re-anchors and to any constant altitude bias applied at the anchor. z
/// offsets are pre-scaled by the scene's verticalScale but NOT terrainScale:
/// parent the model under a node whose z-scale tracks GeoScene::terrainScale.
///
/// appendPoint/updateLastPoint update the vertex buffer incrementally (only
/// the last two vertex pairs change); setPath and scene re-anchors rebuild it.
class FlightPathGeometry : public QQuick3DGeometry
{
    Q_OBJECT
    QML_ELEMENT

    // clang-format off
    Q_PROPERTY(GeoScene*      scene             READ scene             WRITE setScene             NOTIFY sceneChanged)
    Q_PROPERTY(QGeoCoordinate anchorOverride    READ anchorOverride    WRITE setAnchorOverride    NOTIFY anchorOverrideChanged)
    Q_PROPERTY(qreal          startWorldXOffset READ startWorldXOffset WRITE setStartWorldXOffset NOTIFY startWorldXOffsetChanged)
    Q_PROPERTY(QGeoCoordinate anchorCoordinate  READ anchorCoordinate                             NOTIFY anchorCoordinateChanged)
    Q_PROPERTY(int            pointCount        READ pointCount                                   NOTIFY pointCountChanged)
    // clang-format on

public:
    explicit FlightPathGeometry(QQuick3DObject* parent = nullptr);

    /// position 3, incoming direction 3, outgoing direction 3, side flag, highlight flag
    static constexpr int kFloatsPerVertex = 11;

    GeoScene* scene() const { return _scene; }

    void setScene(GeoScene* scene);

    /// Anchors the offsets at this coordinate instead of the first path point, so the ribbon can share its item's
    /// anchor (GeoMapDrapedArea's outline). The first point takes the world copy nearest to the override, and z
    /// offsets are relative to its altitude. Invalid (the default) anchors at the first point.
    QGeoCoordinate anchorOverride() const { return _anchorOverride; }

    void setAnchorOverride(const QGeoCoordinate& anchorOverride);

    /// World-meters x of the first path point relative to anchorCoordinate, when the producer knows it exactly
    /// (DrapedPolygonGeometry::outlineStartOffsetX): a point exactly half a world from the anchor — a full-world
    /// ring's seam — re-unwraps ambiguously from its wrapped longitude. NaN (the default) unwraps the first point
    /// to the world copy nearest the anchor.
    qreal startWorldXOffset() const { return _startWorldXOffset; }

    void setStartWorldXOffset(qreal offsetX);

    /// First path point, or anchorOverride when set (invalid while the path
    /// is empty without one). Place the ribbon's node at this coordinate;
    /// altitude offsets in the buffer are relative to its altitude.
    QGeoCoordinate anchorCoordinate() const
    {
        if (_anchorOverride.isValid()) {
            return _anchorOverride;
        }
        return _points.isEmpty() ? QGeoCoordinate() : _points.first();
    }

    /// The points of the path, without what a break adds to the strip
    int pointCount() const { return static_cast<int>(_points.size()) - (2 * _breakCount); }

    /// Replace the whole path (QGeoCoordinate variants, TrajectoryPoints::list() format).
    /// highlights[i] is the highlight of point i: 0 (or false) for none, 1 (or
    /// true) or 2; missing entries are 0. A segment between differently
    /// highlighted points blends along its length.
    /// An invalid coordinate between two points breaks the ribbon there: nothing
    /// is drawn from the point before it to the one after it.
    Q_INVOKABLE void setPath(const QVariantList& coordinates, const QVariantList& highlights = QVariantList());

    Q_INVOKABLE void appendPoint(const QGeoCoordinate& coordinate);

    /// Replace the last point (TrajectoryPoints emits this for colinear motion)
    Q_INVOKABLE void updateLastPoint(const QGeoCoordinate& coordinate);

    Q_INVOKABLE void clearPath();

signals:
    void sceneChanged();
    void anchorOverrideChanged();
    void startWorldXOffsetChanged();
    void anchorCoordinateChanged();
    void pointCountChanged();

private:
    void _rebuild();
    double _worldXFor(const QGeoCoordinate& coordinate, qsizetype index) const;
    QVector3D _positionFor(const QGeoCoordinate& coordinate, double worldX) const;
    QVector3D _segmentDirection(qsizetype index) const;
    std::pair<QVector3D, QVector3D> _directionsAt(qsizetype index) const;
    void _writeVertexPair(qsizetype index);
    void _growBounds(const QVector3D& position);
    void _appendPoint(const QGeoCoordinate& coordinate, int highlight, bool collapsed);

    GeoScene* _scene = nullptr;
    QGeoCoordinate _anchorOverride;
    qreal _startWorldXOffset = qQNaN();
    /// One vertex pair each. A break is the point before it and the point after it once more, both collapsed,
    /// so that the strip has no area from one line to the next.
    QList<QGeoCoordinate> _points;
    QList<int> _highlights;
    QList<bool> _collapsed;  ///< the pair has no width
    int _breakCount = 0;

    // Incremental mirrors of the GPU buffer so mutations avoid full rebuilds
    QList<double> _worldXs;  ///< world x of each point, on the copy of the world nearest to the point before
    QList<QVector3D> _positions;
    QList<QVector3D> _segmentDirections;
    QByteArray _vertexData;
    QVector3D _minBounds;
    QVector3D _maxBounds;
};
