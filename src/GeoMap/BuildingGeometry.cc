#include "BuildingGeometry.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <span>

#include <QtGui/QVector3D>

#include "SurfacePatchModel.h"
#include "TileMath.h"

BuildingGeometry::BuildingGeometry(QQuick3DObject* parent)
    : QQuick3DGeometry(parent)
{
    _rebuildTimer.setSingleShot(true);
    connect(&_rebuildTimer, &QTimer::timeout, this, &BuildingGeometry::_rebuild);
}

void BuildingGeometry::setSurfaceModel(SurfacePatchModel* surfaceModel)
{
    if (surfaceModel == _surfaceModel) {
        return;
    }
    if (_surfaceModel) {
        disconnect(_surfaceModel, nullptr, this, nullptr);
    }
    _surfaceModel = surfaceModel;
    if (_surfaceModel) {
        // The terrain data rather than the drawn surface: it does not change as the camera moves, and vehicles are
        // placed by it too
        connect(_surfaceModel, &SurfacePatchModel::terrainDataChanged, this, [this](const QRectF& worldRect) {
            if (_isInRegion(worldRect)) {
                _scheduleRebuild(kTerrainDelayMs);
            }
        });
        connect(_surfaceModel, &QObject::destroyed, this, [this] {
            _surfaceModel = nullptr;
            emit surfaceModelChanged();
        });
    }
    emit surfaceModelChanged();
    _scheduleRebuild(0);
}

void BuildingGeometry::setTile(const BuildingTile& tile)
{
    _tile = tile;
    _groundHeights.clear();
    _groundBounds = QRectF();
    for (const BuildingTile::Building& building : tile.buildings()) {
        for (const QGeoCoordinate& point : building.groundPoints) {
            // Not empty, which united() would ignore. Also reaches the points on the edge of a changed region.
            _groundBounds |= QRectF(TileMath::geoToWorld(point) - QPointF(1, 1), QSizeF(2, 2));
        }
    }
    emit tileChanged();
    _scheduleRebuild(0);
}

void BuildingGeometry::_scheduleRebuild(int delayMs)
{
    if (!_rebuildTimer.isActive() || (_rebuildTimer.remainingTime() > delayMs)) {
        _rebuildTimer.start(delayMs);
    }
}

bool BuildingGeometry::_isInRegion(const QRectF& worldRect) const
{
    return worldRect.isNull() || worldRect.intersects(_groundBounds);
}

void BuildingGeometry::_rebuild()
{
    const QList<BuildingTile::Building>& buildings = _tile.buildings();
    if (buildings.isEmpty()) {
        clear();
        update();
        return;
    }

    QList<float> groundHeights;
    groundHeights.reserve(buildings.size());
    for (const BuildingTile::Building& building : buildings) {
        groundHeights.append(_groundHeight(building));
    }
    if (groundHeights == _groundHeights) {
        return;
    }
    _groundHeights = groundHeights;

    QByteArray vertexData = _tile.vertexData();
    const std::span vertices(reinterpret_cast<BuildingTile::Vertex*>(vertexData.data()), static_cast<size_t>(vertexData.size()) / sizeof(BuildingTile::Vertex));
    constexpr float kMax = std::numeric_limits<float>::max();
    QVector3D minBounds(kMax, kMax, kMax);
    QVector3D maxBounds(-kMax, -kMax, -kMax);
    for (qsizetype i = 0; i < buildings.size(); i++) {
        for (BuildingTile::Vertex& vertex : vertices.subspan(static_cast<size_t>(buildings[i].firstVertex), static_cast<size_t>(buildings[i].vertexCount))) {
            vertex.z += groundHeights[i];
            minBounds = QVector3D(std::min(minBounds.x(), vertex.x), std::min(minBounds.y(), vertex.y), std::min(minBounds.z(), vertex.z));
            maxBounds = QVector3D(std::max(maxBounds.x(), vertex.x), std::max(maxBounds.y(), vertex.y), std::max(maxBounds.z(), vertex.z));
        }
    }

    clear();
    setStride(sizeof(BuildingTile::Vertex));
    setVertexData(vertexData);
    setPrimitiveType(QQuick3DGeometry::PrimitiveType::Triangles);
    addAttribute(QQuick3DGeometry::Attribute::PositionSemantic, offsetof(BuildingTile::Vertex, x), QQuick3DGeometry::Attribute::F32Type);
    addAttribute(QQuick3DGeometry::Attribute::NormalSemantic, offsetof(BuildingTile::Vertex, normalX), QQuick3DGeometry::Attribute::F32Type);
    setBounds(minBounds, maxBounds);
    update();
}

float BuildingGeometry::_groundHeight(const BuildingTile::Building& building) const
{
    if (!_surfaceModel) {
        return 0.f;
    }
    double lowest = std::numeric_limits<double>::max();
    for (const QGeoCoordinate& point : building.groundPoints) {
        const double height = _surfaceModel->terrainDataHeightAt(point);
        lowest = std::min(lowest, std::isfinite(height) ? height : 0.0);
    }
    return static_cast<float>(lowest);
}
