/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "GeoMapProjectedPath.h"

#include <cmath>
#include <optional>

#include "GeoMapCamera.h"
#include "GeoScene.h"
#include "SurfacePatchModel.h"
#include "TileMath.h"

GeoMapProjectedPath::GeoMapProjectedPath(QObject* parent)
    : QObject(parent)
{}

void GeoMapProjectedPath::setCoordinates(const QVariantList& coordinates)
{
    if (coordinates == _coordinates) {
        return;
    }
    _coordinates = coordinates;
    _rebuildWithNewAltitudes();
    emit coordinatesChanged();
}

void GeoMapProjectedPath::setScene(GeoScene* scene)
{
    if (scene == _scene) {
        return;
    }
    if (_scene) {
        disconnect(_scene, nullptr, this, nullptr);
    }
    _scene = scene;
    if (_scene) {
        connect(_scene, &GeoScene::sceneOriginChanged, this, &GeoMapProjectedPath::_rebuild);
        connect(_scene, &GeoScene::terrainScaleChanged, this, &GeoMapProjectedPath::_rebuild);
        connect(_scene, &GeoScene::cameraChanged, this, &GeoMapProjectedPath::_connectCamera);
        connect(_scene, &QObject::destroyed, this, [this] {
            _scene = nullptr;
            _connectCamera();
            emit sceneChanged();
        });
    }
    _connectCamera();
    emit sceneChanged();
}

void GeoMapProjectedPath::setSurfaceModel(SurfacePatchModel* surfaceModel)
{
    if (surfaceModel == _surfaceModel) {
        return;
    }
    if (_surfaceModel) {
        disconnect(_surfaceModel, nullptr, this, nullptr);
    }
    _surfaceModel = surfaceModel;
    if (_surfaceModel) {
        connect(_surfaceModel, &SurfacePatchModel::terrainHeightsChanged, this, &GeoMapProjectedPath::_terrainHeightsChanged);
        connect(_surfaceModel, &QObject::destroyed, this, [this] {
            _surfaceModel = nullptr;
            _rebuildWithNewAltitudes();
            emit surfaceModelChanged();
        });
    }
    _rebuildWithNewAltitudes();
    emit surfaceModelChanged();
}

void GeoMapProjectedPath::setAltitudeMode(GeoMapItem::AltitudeMode mode)
{
    if (mode == _altitudeMode) {
        return;
    }
    _altitudeMode = mode;
    _rebuildWithNewAltitudes();
    emit altitudeModeChanged();
}

void GeoMapProjectedPath::_connectCamera()
{
    GeoMapCamera* const camera = _scene ? _scene->camera() : nullptr;
    if (camera == _connectedCamera) {
        _rebuild();
        return;
    }
    if (_connectedCamera) {
        disconnect(_connectedCamera, nullptr, this, nullptr);
    }
    _connectedCamera = camera;
    if (_connectedCamera) {
        connect(_connectedCamera, &GeoMapCamera::scenePoseChanged, this, &GeoMapProjectedPath::_rebuild);
        connect(_connectedCamera, &GeoMapCamera::viewportSizeChanged, this, &GeoMapProjectedPath::_rebuild);
        connect(_connectedCamera, &GeoMapCamera::fieldOfViewChanged, this, &GeoMapProjectedPath::_rebuild);
        connect(_connectedCamera, &QObject::destroyed, this, [this] {
            _connectedCamera = nullptr;
            _rebuild();
        });
    }
    _rebuild();
}

void GeoMapProjectedPath::_terrainHeightsChanged()
{
    if (_altitudeMode != GeoMapItem::AltitudeMode::ClampToGround) {
        return;
    }
    // Most changes are elsewhere
    const QList<double> altitudes = _currentAltitudes();
    if (altitudes != _altitudes) {
        _altitudes = altitudes;
        _rebuild();
    }
}

void GeoMapProjectedPath::_rebuildWithNewAltitudes()
{
    _altitudes = _currentAltitudes();
    _rebuild();
}

QList<double> GeoMapProjectedPath::_currentAltitudes() const
{
    QList<double> altitudes;
    altitudes.reserve(_coordinates.size());
    for (const QVariant& variant : _coordinates) {
        const QGeoCoordinate coordinate = variant.value<QGeoCoordinate>();
        if (_altitudeMode == GeoMapItem::AltitudeMode::Absolute) {
            altitudes.append(std::isfinite(coordinate.altitude()) ? coordinate.altitude() : 0.0);
        } else {
            altitudes.append(_surfaceModel ? _surfaceModel->terrainHeightAt(coordinate) : 0.0);
        }
    }
    return altitudes;
}

void GeoMapProjectedPath::_rebuild()
{
    QVariantList points;
    points.reserve(_coordinates.size());
    bool allProjected = !_coordinates.isEmpty();
    QVariantList lines;
    QVariantList line;
    const auto endLine = [&lines, &line] {
        if (!line.isEmpty()) {
            lines.append(QVariant(line));
            line.clear();
        }
    };
    // The point before, unless the line was ended there
    std::optional<QPointF> previousWorld;
    double previousSceneZ = 0.0;

    GeoMapCamera* const camera = _scene ? _scene->camera() : nullptr;

    for (qsizetype i = 0; i < _coordinates.size(); i++) {
        const QGeoCoordinate coordinate = _coordinates[i].value<QGeoCoordinate>();
        if (!_scene || !camera || !coordinate.isValid()) {
            allProjected = false;
            endLine();
            previousWorld.reset();
            continue;
        }

        // A line takes the short way to its next point, over the antimeridian when that is nearer
        QPointF world = _scene->worldFor(coordinate);
        if (previousWorld) {
            world.setX(TileMath::unwrapWorldX(world.x(), previousWorld->x()));
        }
        const double sceneZ = _altitudes[i] * _scene->verticalScale() * _scene->terrainScale();
        if (previousWorld) {
            const auto segment = camera->worldSegmentToScreen(*previousWorld, previousSceneZ, world, sceneZ);
            if (segment) {
                if (line.isEmpty()) {
                    line.append(segment->from);
                }
                line.append(segment->to);
            }
            if (!segment || segment->toCut) {
                endLine();
            }
        }
        previousWorld = world;
        previousSceneZ = sceneZ;

        const auto screen = camera->worldToScreen(world, sceneZ);
        if (!screen) {
            allProjected = false;
            continue;
        }
        points.append(*screen);
    }

    if (points != _screenPoints) {
        _screenPoints = points;
        emit screenPointsChanged();
    }
    if (allProjected != _projected) {
        _projected = allProjected;
        emit projectedChanged();
    }
    endLine();
    if (lines != _screenLines) {
        _screenLines = lines;
        emit screenLinesChanged();
    }
}

QVariantList GeoMapProjectedPath::circleCoordinates(const QGeoCoordinate& center, double radiusMeters, int segments)
{
    QVariantList coordinates;
    if (!center.isValid() || radiusMeters <= 0.0 || segments < 3) {
        return coordinates;
    }
    coordinates.reserve(segments + 1);
    for (int i = 0; i <= segments; ++i) {
        const double azimuth = (360.0 * i) / segments;
        coordinates.append(QVariant::fromValue(center.atDistanceAndAzimuth(radiusMeters, azimuth)));
    }
    return coordinates;
}
