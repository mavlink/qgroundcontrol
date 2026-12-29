#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QPointF>
#include <QtCore/QRectF>
#include <QtCore/QVariantList>
#include <QtGui/QVector3D>
#include <QtPositioning/QGeoCoordinate>
#include <QtQmlIntegration/qqmlintegration.h>
#include <QtQuick3D/QQuick3DGeometry>

#include "DrapedPolygon.h"
#include "TileMath.h"

class GeoScene;
class SurfacePatchModel;

Q_MOC_INCLUDE("GeoScene.h")
Q_MOC_INCLUDE("SurfacePatchModel.h")

/// The area of a polygon lying on the terrain of the GeoMap 3D scene, as triangles cut from the ones the surface is
/// drawn with (see DrapedPolygon), and its outline on the same surface. closed false lays an open path (a polyline)
/// instead: its line only, with no closing edge and no area. The surface changes its detail all the time
/// while the camera moves, so what each surface patch gives is kept and only the patches that changed are cut again.
///
/// Positions are scene-unit offsets relative to anchorCoordinate, with z as in FenceWallGeometry: pre-scaled by the
/// scene's verticalScale but not terrainScale. The anchor stays where it is while the surface changes under it.
class DrapedPolygonGeometry : public QQuick3DGeometry
{
    Q_OBJECT
    QML_ELEMENT

    // clang-format off
    Q_PROPERTY(GeoScene*          scene               READ scene               WRITE setScene        NOTIFY sceneChanged)
    Q_PROPERTY(SurfacePatchModel* surfaceModel        READ surfaceModel        WRITE setSurfaceModel NOTIFY surfaceModelChanged)
    Q_PROPERTY(QVariantList       coordinates         READ coordinates         WRITE setCoordinates  NOTIFY coordinatesChanged)
    Q_PROPERTY(bool               filled              READ filled              WRITE setFilled       NOTIFY filledChanged)
    Q_PROPERTY(bool               closed              READ closed              WRITE setClosed       NOTIFY closedChanged)
    Q_PROPERTY(QVariantList       holes               READ holes               WRITE setHoles        NOTIFY holesChanged)
    Q_PROPERTY(QGeoCoordinate     anchorCoordinate    READ anchorCoordinate                          NOTIFY anchorCoordinateChanged)
    Q_PROPERTY(QVariantList       outline             READ outline                                   NOTIFY outlineChanged)
    Q_PROPERTY(qreal              outlineStartOffsetX READ outlineStartOffsetX                       NOTIFY outlineStartOffsetXChanged)
    // clang-format on

public:
    explicit DrapedPolygonGeometry(QQuick3DObject* parent = nullptr);

    GeoScene* scene() const { return _scene; }

    void setScene(GeoScene* scene);

    SurfacePatchModel* surfaceModel() const { return _surfaceModel; }

    void setSurfaceModel(SurfacePatchModel* surfaceModel);

    /// Polygon vertices (QGeoCoordinate variants), unclosed. Fewer than three valid ones is no polygon; an open
    /// path needs only two.
    QVariantList coordinates() const { return _coordinates; }

    void setCoordinates(const QVariantList& coordinates);

    /// False builds the outline only, for a polygon that draws no area
    bool filled() const { return _filled; }

    void setFilled(bool filled);

    /// False makes coordinates an open path: its line ends at the last vertex instead of closing on the first
    bool closed() const { return _closed; }

    void setClosed(bool closed);

    /// Rings inside the polygon that its area leaves out, each a list of vertices as coordinates is. The outline
    /// goes around each of them too.
    QVariantList holes() const { return _holes; }

    void setHoles(const QVariantList& holes);

    /// Where the model's node goes: the ring's longitude midpoint, at the terrain altitude it had when the polygon
    /// was set (invalid without a polygon). Its nearest world copy is the one the mesh is built on, so a node placed
    /// by it lands the offsets on that copy (GeoMapItem unwraps the anchor on its own).
    QGeoCoordinate anchorCoordinate() const { return _anchorCoordinate; }

    /// The polygon's edges on the surface: a line of QGeoCoordinates at their terrain altitude, closed unless the
    /// shape is an open path. Each hole follows as a closed line of its own, after an invalid coordinate.
    QVariantList outline() const { return _outline; }

    /// World-meters x of the outline's first point relative to anchorCoordinate, exact on the mesh's world copy.
    /// A full-world ring's seam vertex is half a world from the anchor, where re-unwrapping its wrapped longitude
    /// is ambiguous: feed this to FlightPathGeometry::startWorldXOffset instead (0 without an outline).
    qreal outlineStartOffsetX() const { return _outlineStartOffsetX; }

signals:
    void sceneChanged();
    void surfaceModelChanged();
    void coordinatesChanged();
    void filledChanged();
    void closedChanged();
    void holesChanged();
    void anchorCoordinateChanged();
    void outlineChanged();
    void outlineStartOffsetXChanged();

private slots:
    void _rebuild();

private:
    /// The polygon on one surface patch
    struct Piece
    {
        size_t signature = 0;  ///< of the patch when it was cut, see SurfacePatchModel::RenderedPatch
        QByteArray positions;  ///< vertex data: x, y, z floats as offsets from the anchor
        QVector3D minBounds;
        QVector3D maxBounds;
        QList<DrapedPolygon::Crossing> crossings;
    };

    /// One rebuild per event-loop turn: terrain tiles arrive in bursts. surfaceOnly is a rebuild for a change of the
    /// surface, which keeps the pieces of the patches that did not change.
    void _scheduleRebuild(bool surfaceOnly = false);
    /// Cuts the patches that changed; false when the surface under the polygon is as it was
    bool _updatePieces();
    /// Lays the outline over the pieces. Vertices beyond the surface take the terrain height there.
    void _updateOutline(bool hasPolygon);
    /// The terrain beyond the surface changed under the outline, which no piece shows
    bool _heightsBeyondSurfaceChanged() const;
    void _setAnchorCoordinate(const QGeoCoordinate& anchorCoordinate);
    void _setOutlineStartOffsetX(double offsetX);
    /// The rings of the coordinates and holes. Each edge takes the short way, over the antimeridian when that is
    /// nearer, so the rings are whole in world meters.
    void _updateRings();
    /// Moves the rings to the copy of the world that the scene shows, where the surface under the polygon is,
    /// and anchors the offsets at the ring's longitude midpoint on that copy
    void _moveToViewedCopy();
    void _setOutline(const QVariantList& outline);

    GeoScene* _scene = nullptr;
    SurfacePatchModel* _surfaceModel = nullptr;
    QVariantList _coordinates;
    QList<QPointF> _ring;  ///< valid vertices in world meters
    bool _filled = true;
    bool _closed = true;
    QVariantList _holes;
    QList<QList<QPointF>> _holeRings;  ///< their valid vertices in world meters
    QPointF _anchorWorld;              ///< ring longitude midpoint on the viewed copy: the origin of the offsets
    QGeoCoordinate _anchorCoordinate;
    QVariantList _outline;
    double _outlineStartOffsetX = 0.0;
    DrapedPolygon::Shape _shape;
    QRectF _bounds;  ///< of the ring, with a margin: the surface under the polygon
    QHash<TileMath::TileKey, Piece> _pieces;
    /// Outline vertices beyond the surface, at the height they got
    QList<DrapedPolygon::Vertex> _beyondSurface;
    double _anchorHeight = 0.0;
    bool _rebuildPending = false;
    bool _inputsChanged = true;
};
