/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "FlightPathGeometry.h"

#include <cmath>
#include <utility>

#include <QtCore/QByteArray>
#include <QtCore/QPointF>
#include <QtCore/qminmax.h>
#include <QtCore/qnumeric.h>
#include <QtGui/QVector3D>

#include "GeoScene.h"
#include "TileMath.h"

FlightPathGeometry::FlightPathGeometry(QQuick3DObject* parent) : QQuick3DGeometry(parent)
{
    _rebuild();
}

void FlightPathGeometry::setScene(GeoScene* scene)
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
        connect(_scene, &GeoScene::sceneOriginChanged, this, &FlightPathGeometry::_rebuild);
        connect(_scene, &QObject::destroyed, this, [this] {
            _scene = nullptr;
            emit sceneChanged();
            _rebuild();
        });
    }
    emit sceneChanged();
    _rebuild();
}

void FlightPathGeometry::setAnchorOverride(const QGeoCoordinate& anchorOverride)
{
    if (anchorOverride == _anchorOverride) {
        return;
    }
    _anchorOverride = anchorOverride;
    emit anchorOverrideChanged();
    emit anchorCoordinateChanged();
    _rebuild();
}

void FlightPathGeometry::setStartWorldXOffset(qreal offsetX)
{
    if ((offsetX == _startWorldXOffset) || (qIsNaN(offsetX) && qIsNaN(_startWorldXOffset))) {
        return;
    }
    _startWorldXOffset = offsetX;
    emit startWorldXOffsetChanged();
    _rebuild();
}

void FlightPathGeometry::setPath(const QVariantList& coordinates, const QVariantList& highlights)
{
    _points.clear();
    _highlights.clear();
    _collapsed.clear();
    _breakCount = 0;
    _points.reserve(coordinates.size());
    _highlights.reserve(coordinates.size());
    _collapsed.reserve(coordinates.size());
    bool breakPending = false;
    for (qsizetype i = 0; i < coordinates.size(); i++) {
        const QGeoCoordinate coordinate = coordinates[i].value<QGeoCoordinate>();
        if (!coordinate.isValid()) {
            breakPending = !_points.isEmpty();
            continue;
        }
        const bool highlight = (i < highlights.size()) && highlights[i].toBool();
        if (breakPending) {
            breakPending = false;
            _breakCount++;
            _appendPoint(_points.last(), _highlights.last(), true /* collapsed */);
            _appendPoint(coordinate, highlight, true /* collapsed */);
        }
        _appendPoint(coordinate, highlight, false /* collapsed */);
    }
    emit anchorCoordinateChanged();
    emit pointCountChanged();
    _rebuild();
}

void FlightPathGeometry::appendPoint(const QGeoCoordinate& coordinate)
{
    if (!coordinate.isValid()) {
        return;
    }
    _appendPoint(coordinate, false /* highlight */, false /* collapsed */);
    if (_points.size() == 1) {
        emit anchorCoordinateChanged();
    }
    emit pointCountChanged();
    if (!_scene || (_points.size() < 3)) {
        _rebuild();
        return;
    }

    // Incremental: only the new vertex pair and the previous point's outgoing direction change
    const qsizetype last = _points.size() - 1;
    _worldXs.append(_worldXFor(coordinate, last));
    _positions.append(_positionFor(coordinate, _worldXs.last()));
    _segmentDirections.append(_segmentDirection(last - 1));
    _vertexData.resize(_vertexData.size() + (2 * kFloatsPerVertex * static_cast<qsizetype>(sizeof(float))));
    _writeVertexPair(last - 1);
    _writeVertexPair(last);
    _growBounds(_positions.last());
    setVertexData(_vertexData);
    setBounds(_minBounds, _maxBounds);
    update();
}

void FlightPathGeometry::updateLastPoint(const QGeoCoordinate& coordinate)
{
    if (!coordinate.isValid() || _points.isEmpty()) {
        return;
    }
    _points.last() = coordinate;
    const bool startsLine = (_points.size() > 1) && _collapsed[_points.size() - 2];
    if (startsLine) {
        // The pair that brings the strip here over a break stays with the point
        _points[_points.size() - 2] = coordinate;
    }
    if (_points.size() == 1) {
        emit anchorCoordinateChanged();
    }
    if (!_scene || (_points.size() < 2)) {
        _rebuild();
        return;
    }

    // Incremental: rewrite the last two vertex pairs and upload just that byte range
    const qsizetype last = _points.size() - 1;
    if (startsLine) {
        _worldXs[last - 1] = _worldXFor(coordinate, last - 1);
    }
    _worldXs.last() = _worldXFor(coordinate, last);
    _positions.last() = _positionFor(coordinate, _worldXs.last());
    if (startsLine) {
        _positions[last - 1] = _positions.last();
    }
    _segmentDirections.last() = _segmentDirection(last - 1);
    _writeVertexPair(last - 1);
    _writeVertexPair(last);
    _growBounds(_positions.last());  // grow-only: bounds stay conservative if the point retreats
    const qsizetype offset = (last - 1) * 2 * kFloatsPerVertex * static_cast<qsizetype>(sizeof(float));
    const qsizetype length = 4 * kFloatsPerVertex * static_cast<qsizetype>(sizeof(float));
    setVertexData(static_cast<int>(offset), QByteArray(_vertexData.constData() + offset, length));
    setBounds(_minBounds, _maxBounds);
    update();
}

void FlightPathGeometry::clearPath()
{
    if (_points.isEmpty()) {
        return;
    }
    _points.clear();
    _highlights.clear();
    _collapsed.clear();
    _breakCount = 0;
    emit anchorCoordinateChanged();
    emit pointCountChanged();
    _rebuild();
}

void FlightPathGeometry::_appendPoint(const QGeoCoordinate& coordinate, bool highlight, bool collapsed)
{
    _points.append(coordinate);
    _highlights.append(highlight);
    _collapsed.append(collapsed);
}

void FlightPathGeometry::_rebuild()
{
    _worldXs.clear();
    _positions.clear();
    _segmentDirections.clear();
    _vertexData.clear();

    if (!_scene || (_points.size() < 2)) {
        clear();
        setStride(kFloatsPerVertex * sizeof(float));
        setVertexData(QByteArray());
        setPrimitiveType(QQuick3DGeometry::PrimitiveType::TriangleStrip);
        setBounds(QVector3D(), QVector3D());
        update();
        return;
    }

    _worldXs.reserve(_points.size());
    _positions.reserve(_points.size());
    for (qsizetype i = 0; i < _points.size(); i++) {
        _worldXs.append(_worldXFor(_points[i], i));
        _positions.append(_positionFor(_points[i], _worldXs.last()));
    }

    _segmentDirections.reserve(_positions.size() - 1);
    for (qsizetype i = 0; i < _positions.size() - 1; i++) {
        _segmentDirections.append(_segmentDirection(i));
    }

    _vertexData.resize(_positions.size() * 2 * kFloatsPerVertex * static_cast<qsizetype>(sizeof(float)));
    _minBounds = _positions.first();
    _maxBounds = _positions.first();
    for (qsizetype i = 0; i < _positions.size(); i++) {
        _writeVertexPair(i);
        _growBounds(_positions[i]);
    }

    clear();
    setStride(kFloatsPerVertex * sizeof(float));
    setVertexData(_vertexData);
    setPrimitiveType(QQuick3DGeometry::PrimitiveType::TriangleStrip);
    addAttribute(QQuick3DGeometry::Attribute::PositionSemantic, 0, QQuick3DGeometry::Attribute::F32Type);
    addAttribute(QQuick3DGeometry::Attribute::NormalSemantic, 3 * sizeof(float), QQuick3DGeometry::Attribute::F32Type);
    addAttribute(QQuick3DGeometry::Attribute::TangentSemantic, 6 * sizeof(float), QQuick3DGeometry::Attribute::F32Type);
    addAttribute(QQuick3DGeometry::Attribute::TexCoord0Semantic, 9 * sizeof(float),
                 QQuick3DGeometry::Attribute::F32Type);
    setBounds(_minBounds, _maxBounds);
    update();
}

// The copy nearest to the point before index, the first nearest to the anchor (itself, unless
// overridden) or at the producer's exact startWorldXOffset: a path over the antimeridian carries
// on across it
double FlightPathGeometry::_worldXFor(const QGeoCoordinate& coordinate, qsizetype index) const
{
    const double worldX = TileMath::geoToWorld(coordinate).x();
    if (index > 0) {
        return TileMath::unwrapWorldX(worldX, _worldXs[index - 1]);
    }
    const double anchorX = TileMath::geoToWorld(anchorCoordinate()).x();
    if (std::isfinite(_startWorldXOffset)) {
        return anchorX + _startWorldXOffset;
    }
    return TileMath::unwrapWorldX(worldX, anchorX);
}

// Anchor-relative offset in double: exact regardless of scene origin
QVector3D FlightPathGeometry::_positionFor(const QGeoCoordinate& coordinate, double worldX) const
{
    const QGeoCoordinate anchor = anchorCoordinate();
    const QPointF anchorWorld = TileMath::geoToWorld(anchor);
    const double anchorAltitude = std::isfinite(anchor.altitude()) ? anchor.altitude() : 0.0;
    const QPointF world = TileMath::geoToWorld(coordinate);
    const double altitude = std::isfinite(coordinate.altitude()) ? coordinate.altitude() : 0.0;
    return QVector3D(static_cast<float>(worldX - anchorWorld.x()), static_cast<float>(world.y() - anchorWorld.y()),
                     static_cast<float>((altitude - anchorAltitude) * _scene->verticalScale()));
}

// Unit 3D tangent of the segment starting at point index (vertical climbs keep
// a valid direction); degenerate segments (repeated points) reuse the previous direction
QVector3D FlightPathGeometry::_segmentDirection(qsizetype index) const
{
    const QVector3D direction = _positions[index + 1] - _positions[index];
    if (!qFuzzyIsNull(direction.lengthSquared())) {
        return direction.normalized();
    }
    return (index > 0) ? _segmentDirections[index - 1] : QVector3D(0.0f, 1.0f, 0.0f);
}

// The directions of the segments into and out of a point. A line ends at a break as it does at the end of the path:
// the direction across the break is not its own, so the one segment the point has stands for both.
std::pair<QVector3D, QVector3D> FlightPathGeometry::_directionsAt(qsizetype index) const
{
    const bool startsLine = (index == 0) || _collapsed[index - 1];
    const bool endsLine = (index == _positions.size() - 1) || _collapsed[index + 1];
    if (startsLine && (!endsLine || (index == 0))) {
        return {_segmentDirections[index], _segmentDirections[index]};
    }
    if (endsLine) {
        return {_segmentDirections[index - 1], _segmentDirections[index - 1]};
    }
    return {_segmentDirections[index - 1], _segmentDirections[index]};
}

void FlightPathGeometry::_writeVertexPair(qsizetype index)
{
    const QVector3D& position = _positions[index];
    const auto [incoming, outgoing] = _directionsAt(index);
    const float highlight = _highlights[index] ? 1.0f : 0.0f;
    float* vertex = reinterpret_cast<float*>(_vertexData.data()) + (index * 2 * kFloatsPerVertex);
    // Without a side the shader gives the pair no width
    const float width = _collapsed[index] ? 0.0f : 1.0f;
    for (const float side : {-width, width}) {
        *vertex++ = position.x();
        *vertex++ = position.y();
        *vertex++ = position.z();
        *vertex++ = incoming.x();
        *vertex++ = incoming.y();
        *vertex++ = incoming.z();
        *vertex++ = outgoing.x();
        *vertex++ = outgoing.y();
        *vertex++ = outgoing.z();
        *vertex++ = side;
        *vertex++ = highlight;
    }
}

void FlightPathGeometry::_growBounds(const QVector3D& position)
{
    _minBounds = QVector3D(qMin(_minBounds.x(), position.x()), qMin(_minBounds.y(), position.y()),
                           qMin(_minBounds.z(), position.z()));
    _maxBounds = QVector3D(qMax(_maxBounds.x(), position.x()), qMax(_maxBounds.y(), position.y()),
                           qMax(_maxBounds.z(), position.z()));
}
