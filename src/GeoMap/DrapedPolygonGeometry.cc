#include "DrapedPolygonGeometry.h"

#include <cmath>
#include <optional>

#include <QtCore/QByteArray>
#include <QtCore/QRectF>

#include "DrapedPolygon.h"
#include "GeoScene.h"
#include "SurfacePatchModel.h"
#include "TileMath.h"

namespace {
constexpr int kDrapedFloatsPerVertex = 3;

/// World meters around the polygon's bounds the surface is asked for. A line due north or due east has bounds
/// without an area, which overlap no patch.
constexpr double kDrapedBoundsMargin = 1.0;

/// Each vertex is the copy nearest to the one before it, the first to referenceX when there is one: an edge takes
/// the short way, over the antimeridian when that is nearer
QList<QPointF> worldRing(const QVariantList& coordinates, std::optional<double> referenceX = std::nullopt)
{
    QList<QPointF> ring;
    ring.reserve(coordinates.size());
    for (const QVariant& variant : coordinates) {
        const QGeoCoordinate coordinate = variant.value<QGeoCoordinate>();
        if (coordinate.isValid()) {
            QPointF world = TileMath::geoToWorld(coordinate);
            if (referenceX) {
                world.setX(TileMath::unwrapWorldX(world.x(), *referenceX));
            }
            referenceX = world.x();
            ring.append(world);
        }
    }
    return ring;
}
}  // namespace

DrapedPolygonGeometry::DrapedPolygonGeometry(QQuick3DObject* parent)
    : QQuick3DGeometry(parent)
{
    _rebuild();
}

void DrapedPolygonGeometry::setScene(GeoScene* scene)
{
    if (scene == _scene) {
        return;
    }
    if (_scene) {
        disconnect(_scene, nullptr, this, nullptr);
    }
    _scene = scene;
    if (_scene) {
        // verticalScale follows the origin latitude, so z offsets drift on re-anchor
        connect(_scene, &GeoScene::sceneOriginChanged, this, [this] { _scheduleRebuild(); });
        connect(_scene, &QObject::destroyed, this, [this] {
            _scene = nullptr;
            emit sceneChanged();
            _scheduleRebuild();
        });
    }
    emit sceneChanged();
    _scheduleRebuild();
}

void DrapedPolygonGeometry::setSurfaceModel(SurfacePatchModel* surfaceModel)
{
    if (surfaceModel == _surfaceModel) {
        return;
    }
    if (_surfaceModel) {
        disconnect(_surfaceModel, nullptr, this, nullptr);
    }
    _surfaceModel = surfaceModel;
    if (_surfaceModel) {
        // Patches come and go all over the map as the camera moves
        connect(_surfaceModel, &SurfacePatchModel::terrainHeightsChanged, this,
                [this] { _scheduleRebuild(true /* surfaceOnly */); });
        connect(_surfaceModel, &QObject::destroyed, this, [this] {
            _surfaceModel = nullptr;
            emit surfaceModelChanged();
            _scheduleRebuild();
        });
    }
    emit surfaceModelChanged();
    _scheduleRebuild();
}

void DrapedPolygonGeometry::setCoordinates(const QVariantList& coordinates)
{
    if (coordinates == _coordinates) {
        return;
    }
    _coordinates = coordinates;
    _updateRings();
    emit coordinatesChanged();
    _scheduleRebuild();
}

void DrapedPolygonGeometry::setFilled(bool filled)
{
    if (filled == _filled) {
        return;
    }
    _filled = filled;
    emit filledChanged();
    _scheduleRebuild();
}

void DrapedPolygonGeometry::setClosed(bool closed)
{
    if (closed == _closed) {
        return;
    }
    _closed = closed;
    emit closedChanged();
    _scheduleRebuild();
}

void DrapedPolygonGeometry::setHoles(const QVariantList& holes)
{
    if (holes == _holes) {
        return;
    }
    _holes = holes;
    _updateRings();
    emit holesChanged();
    _scheduleRebuild();
}

void DrapedPolygonGeometry::_updateRings()
{
    _ring = worldRing(_coordinates);
    _holeRings.clear();
    for (const QVariant& hole : std::as_const(_holes)) {
        _holeRings.append(worldRing(hole.toList(), _ring.isEmpty() ? std::nullopt : std::optional(_ring.first().x())));
    }
}

void DrapedPolygonGeometry::_moveToViewedCopy()
{
    if (!_scene || _ring.isEmpty()) {
        return;
    }
    // The copy is chosen by the ring's longitude midpoint, which also anchors the offsets: the
    // nearest copy of the first vertex of a ring wider than 180 degrees can be a world width away
    // from the camera inside the ring, for the mesh and for GeoMapItem unwrapping the anchor
    double minX = _ring.first().x();
    double maxX = minX;
    for (const QPointF& point : std::as_const(_ring)) {
        minX = qMin(minX, point.x());
        maxX = qMax(maxX, point.x());
    }
    const QPointF mid((minX + maxX) / 2, _ring.first().y());
    const double offset = _scene->nearestWorld(mid).x() - mid.x();
    const double shift = std::round(offset / TileMath::worldSize()) * TileMath::worldSize();
    _anchorWorld = QPointF(mid.x() + shift, mid.y());
    if (shift == 0.0) {
        return;
    }
    for (QPointF& point : _ring) {
        point.rx() += shift;
    }
    for (QList<QPointF>& hole : _holeRings) {
        for (QPointF& point : hole) {
            point.rx() += shift;
        }
    }
    _inputsChanged = true;
}

void DrapedPolygonGeometry::_scheduleRebuild(bool surfaceOnly)
{
    if (!surfaceOnly) {
        _inputsChanged = true;
    }
    if (_rebuildPending) {
        return;
    }
    _rebuildPending = true;
    QMetaObject::invokeMethod(this, &DrapedPolygonGeometry::_rebuild, Qt::QueuedConnection);
}

bool DrapedPolygonGeometry::_updatePieces()
{
    bool changed = false;
    QHash<TileMath::TileKey, Piece> pieces;
    const QList<SurfacePatchModel::RenderedPatch> patches = _surfaceModel->renderedPatches(_bounds);
    pieces.reserve(patches.size());
    const QPointF origin = _anchorWorld;
    const double verticalScale = _scene->verticalScale();
    for (const SurfacePatchModel::RenderedPatch& patch : patches) {
        const auto kept = _pieces.constFind(patch.key);
        if ((kept != _pieces.cend()) && (kept->signature == patch.signature)) {
            pieces.insert(patch.key, *kept);
            continue;
        }
        changed = true;
        const DrapedPolygon::Piece cut = _shape.drape(_surfaceModel->renderedTriangles(patch, _bounds), _filled);
        Piece piece;
        piece.signature = patch.signature;
        piece.crossings = cut.crossings;
        piece.positions.resize(cut.area.size() * kDrapedFloatsPerVertex * static_cast<qsizetype>(sizeof(float)));
        float* out = reinterpret_cast<float*>(piece.positions.data());
        float minBounds[kDrapedFloatsPerVertex] = {0.0f, 0.0f, 0.0f};
        float maxBounds[kDrapedFloatsPerVertex] = {0.0f, 0.0f, 0.0f};
        const DrapedPolygon::Vertex* const first = cut.area.constData();
        const DrapedPolygon::Vertex* const end = first + cut.area.size();
        for (const DrapedPolygon::Vertex* vertex = first; vertex != end; vertex++) {
            const float position[kDrapedFloatsPerVertex] = {
                static_cast<float>(vertex->x - origin.x()), static_cast<float>(vertex->y - origin.y()),
                static_cast<float>((vertex->z - _anchorHeight) * verticalScale)};
            for (int axis = 0; axis < kDrapedFloatsPerVertex; axis++) {
                *out++ = position[axis];
                if ((vertex == first) || (position[axis] < minBounds[axis])) {
                    minBounds[axis] = position[axis];
                }
                if ((vertex == first) || (position[axis] > maxBounds[axis])) {
                    maxBounds[axis] = position[axis];
                }
            }
        }
        piece.minBounds = QVector3D(minBounds[0], minBounds[1], minBounds[2]);
        piece.maxBounds = QVector3D(maxBounds[0], maxBounds[1], maxBounds[2]);
        pieces.insert(patch.key, piece);
    }
    changed = changed || (pieces.size() != _pieces.size());
    _pieces = pieces;
    return changed;
}

void DrapedPolygonGeometry::_updateOutline(bool hasPolygon)
{
    QVariantList outline;
    double startOffsetX = 0.0;
    bool haveStart = false;
    _beyondSurface.clear();
    if (hasPolygon) {
        QList<QList<DrapedPolygon::Crossing>> crossings;
        crossings.reserve(_pieces.size());
        for (const Piece& piece : std::as_const(_pieces)) {
            crossings.append(piece.crossings);
        }
        const QList<DrapedPolygon::Vertex> line = _shape.outline(crossings, [this](const QPointF& world) {
            const double height = _surfaceModel->terrainHeightAt(TileMath::worldToGeo(world));
            _beyondSurface.append(DrapedPolygon::Vertex{world.x(), world.y(), height});
            return height;
        });
        outline.reserve(line.size());
        for (const DrapedPolygon::Vertex& vertex : line) {
            if (vertex.isBreak()) {
                outline.append(QVariant::fromValue(QGeoCoordinate()));
                continue;
            }
            if (!haveStart) {
                haveStart = true;
                startOffsetX = vertex.x - _anchorWorld.x();
            }
            QGeoCoordinate coordinate = TileMath::worldToGeo(QPointF(vertex.x, vertex.y));
            coordinate.setAltitude(vertex.z);
            outline.append(QVariant::fromValue(coordinate));
        }
    }
    // Published before the outline, so its FlightPathGeometry takes the new offset with the new path
    _setOutlineStartOffsetX(startOffsetX);
    _setOutline(outline);
}

bool DrapedPolygonGeometry::_heightsBeyondSurfaceChanged() const
{
    for (const DrapedPolygon::Vertex& vertex : _beyondSurface) {
        if (_surfaceModel->terrainHeightAt(TileMath::worldToGeo(QPointF(vertex.x, vertex.y))) != vertex.z) {
            return true;
        }
    }
    return false;
}

void DrapedPolygonGeometry::_rebuild()
{
    _rebuildPending = false;

    _moveToViewedCopy();
    const bool hasPolygon = _scene && _surfaceModel && (_ring.size() >= (_closed ? 3 : 2));
    if (_inputsChanged) {
        _pieces.clear();
        _shape = DrapedPolygon::Shape(hasPolygon ? _ring : QList<QPointF>(), _closed, _holeRings);
        if (hasPolygon) {
            QPointF minCorner = _ring.first();
            QPointF maxCorner = _ring.first();
            for (const QPointF& point : std::as_const(_ring)) {
                minCorner = QPointF(qMin(minCorner.x(), point.x()), qMin(minCorner.y(), point.y()));
                maxCorner = QPointF(qMax(maxCorner.x(), point.x()), qMax(maxCorner.y(), point.y()));
            }
            _bounds = QRectF(minCorner - QPointF(kDrapedBoundsMargin, kDrapedBoundsMargin),
                             maxCorner + QPointF(kDrapedBoundsMargin, kDrapedBoundsMargin));
            _anchorHeight = _surfaceModel->terrainHeightAt(TileMath::worldToGeo(_anchorWorld));
        }
    }
    const bool piecesChanged = hasPolygon && _updatePieces();
    if (!_inputsChanged && !piecesChanged) {
        // The pieces, and with them the area, are as they were
        if (hasPolygon && _heightsBeyondSurfaceChanged()) {
            _updateOutline(hasPolygon);
        }
        return;
    }
    _inputsChanged = false;

    QGeoCoordinate anchor;
    if (hasPolygon) {
        anchor = TileMath::worldToGeo(_anchorWorld);
        anchor.setAltitude(_anchorHeight);
    }
    // Published before the outline, so its FlightPathGeometry re-anchors before taking the new path
    _setAnchorCoordinate(anchor);

    _updateOutline(hasPolygon);

    qsizetype dataSize = 0;
    QVector3D minBounds;
    QVector3D maxBounds;
    if (hasPolygon) {
        for (const Piece& piece : std::as_const(_pieces)) {
            if (piece.positions.isEmpty()) {
                continue;
            }
            const bool first = dataSize == 0;
            minBounds =
                first ? piece.minBounds
                      : QVector3D(qMin(minBounds.x(), piece.minBounds.x()), qMin(minBounds.y(), piece.minBounds.y()),
                                  qMin(minBounds.z(), piece.minBounds.z()));
            maxBounds =
                first ? piece.maxBounds
                      : QVector3D(qMax(maxBounds.x(), piece.maxBounds.x()), qMax(maxBounds.y(), piece.maxBounds.y()),
                                  qMax(maxBounds.z(), piece.maxBounds.z()));
            dataSize += piece.positions.size();
        }
    }

    QByteArray vertexData;
    vertexData.reserve(dataSize);
    for (const Piece& piece : std::as_const(_pieces)) {
        vertexData.append(piece.positions);
    }
    clear();
    setStride(kDrapedFloatsPerVertex * sizeof(float));
    setPrimitiveType(QQuick3DGeometry::PrimitiveType::Triangles);
    setVertexData(vertexData);
    if (!vertexData.isEmpty()) {
        addAttribute(QQuick3DGeometry::Attribute::PositionSemantic, 0, QQuick3DGeometry::Attribute::F32Type);
    }
    setBounds(minBounds, maxBounds);
    update();
}

void DrapedPolygonGeometry::_setAnchorCoordinate(const QGeoCoordinate& anchorCoordinate)
{
    if (anchorCoordinate == _anchorCoordinate) {
        return;
    }
    _anchorCoordinate = anchorCoordinate;
    emit anchorCoordinateChanged();
}

void DrapedPolygonGeometry::_setOutlineStartOffsetX(double offsetX)
{
    if (offsetX == _outlineStartOffsetX) {
        return;
    }
    _outlineStartOffsetX = offsetX;
    emit outlineStartOffsetXChanged();
}

void DrapedPolygonGeometry::_setOutline(const QVariantList& outline)
{
    if (outline == _outline) {
        return;
    }
    _outline = outline;
    emit outlineChanged();
}
