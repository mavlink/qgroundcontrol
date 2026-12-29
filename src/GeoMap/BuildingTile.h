#pragma once

#include <array>

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtPositioning/QGeoCoordinate>
#include <QtQmlIntegration/qqmlintegration.h>

/// Outline of a building on the ground. Rings are not closed: the last point is not the first one again.
struct BuildingFootprint
{
    QList<QGeoCoordinate> outline;
    QList<QList<QGeoCoordinate>> holes;  ///< Courtyards
    double height = 0.0;                 ///< Meters from the ground to the roof
};

/// The extruded buildings of one map tile, before they are placed on the terrain (see BuildingGeometry).
///
/// Vertices are relative to the anchor: x and y in mercator meters, z in true meters from each building's own ground.
class BuildingTile
{
    Q_GADGET
    QML_VALUE_TYPE(buildingTile)

    // clang-format off
    Q_PROPERTY(QGeoCoordinate anchor READ anchor CONSTANT)
    // clang-format on

public:
    /// Vertex buffer layout: position, then normal
    struct Vertex
    {
        float x = 0.f;
        float y = 0.f;
        float z = 0.f;
        float normalX = 0.f;
        float normalY = 0.f;
        float normalZ = 0.f;
    };

    struct Building
    {
        std::array<QGeoCoordinate, 4> groundPoints;  ///< Corners of the outline's bounds, to find the ground at
        qsizetype firstVertex = 0;
        qsizetype vertexCount = 0;
    };

    static constexpr int kZoom = 16;  ///< About 600 m at the equator: few enough models for a city, small enough to update

    /// Walls start this far below the ground, so that none shows a gap where the drawn terrain is coarser than its data
    static constexpr float kFoundationDepth = 5.f;

    /// Each building goes to the tile of its first point. Those without an area or a height are left out.
    static QList<BuildingTile> fromFootprints(const QList<BuildingFootprint>& footprints);

    QGeoCoordinate anchor() const { return _anchor; }

    const QList<Building>& buildings() const { return _buildings; }

    /// Vertex triangles, counterclockwise from outside
    const QByteArray& vertexData() const { return _vertexData; }

private:
    void _add(const BuildingFootprint& footprint);

    QGeoCoordinate _anchor;
    QList<Building> _buildings;
    QByteArray _vertexData;
};
