#pragma once

#include <array>
#include <cmath>
#include <functional>

#include <QtCore/QList>
#include <QtCore/QPointF>
#include <QtCore/QRectF>

#include "PatchMesh.h"

/// A polygon laid on the rendered surface: its area and outline cut along the triangles the surface is drawn with, so
/// that both lie on what is drawn instead of crossing it between the polygon's vertices. The surface is taken a batch
/// of triangles at a time (a patch), so that a change to part of it only needs that part laid again. The polygon may
/// have holes. An open path (a polyline) is laid the same way: only its line, with no closing edge and no area.
namespace DrapedPolygon {

/// World meters, with the height of the surface in true meters
struct Vertex
{
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    /// Not a point: where an outline goes from one ring to the next, see Shape::outline
    bool isBreak() const { return std::isnan(x); }
};

/// Where a polygon edge enters or leaves a surface triangle
struct Crossing
{
    qsizetype edge = 0;  ///< from vertex edge to the next one of its ring, counting the holes' after the outer ring's
    double fraction = 0.0;  ///< 0..1 along the edge
    double height = 0.0;
};

/// The polygon on one batch of surface triangles
struct Piece
{
    QList<Vertex> area;  ///< the part of each triangle inside the polygon, as triangles (three vertices each)
    QList<Crossing> crossings;
};

class Shape
{
public:
    /// ring is the polygon's vertices in world meters, unclosed, in either winding; it may be concave. One that
    /// crosses itself, as a vertex dragged over an edge leaves it, is outlined but has no area. A vertex that
    /// repeats the one before it, or the last one the first, is left out. Fewer than three vertices is no polygon.
    /// closed false makes ring an open path: its line ends at the last vertex and it has no area, so two vertices
    /// are enough and one that ends where it starts keeps its last vertex.
    /// holes are rings inside a closed ring that its area leaves out, each as ring is given. One with fewer than three
    /// vertices is left out. A hole that crosses the ring, or another hole, leaves the polygon without an area.
    explicit Shape(const QList<QPointF>& ring = {}, bool closed = true, const QList<QList<QPointF>>& holes = {});

    bool isValid() const { return _ring.count() >= (_closed ? 3 : 2); }

    /// withArea false leaves the area out, for a polygon that is only outlined
    Piece drape(const QList<PatchMesh::Triangle>& surface, bool withArea = true) const;

    /// The polygon's edges as a closed line (first vertex repeated), or an open path's as the line through its
    /// vertices, with a point wherever an edge crosses from one surface triangle to another, from the crossings of
    /// every piece. heightAt answers the height of ring vertices no surface triangle covers. Empty without a polygon.
    /// Each hole follows as a closed line of its own, after a vertex that isBreak().
    QList<Vertex> outline(const QList<QList<Crossing>>& crossings,
                          const std::function<double(const QPointF&)>& heightAt) const;

private:
    using Corners = std::array<QPointF, 3>;

    bool _crossesItself() const;
    int _band(double y) const;
    int _column(double x) const;
    /// Even-odd rule
    bool _contains(const QPointF& point) const;

    qsizetype _edgeCount() const { return _closed ? _ring.count() : (_ring.count() - 1); }

    /// Where the edge from vertex edge goes: the next vertex of its ring
    const QPointF& _edgeEnd(qsizetype edge) const { return _ring[_edgeEnds[edge]]; }

    QList<QPointF> _ring;          ///< the vertices of the outer ring, then those of each hole
    QList<qsizetype> _ringStarts;  ///< the first vertex of each of them
    QList<qsizetype> _edgeEnds;    ///< by vertex, the vertex its edge goes to
    bool _closed = true;
    QList<Corners> _parts;  ///< the polygon as counterclockwise triangles
    QList<QRectF> _partBounds;

    // A grid over the ring's bounds, so that a surface triangle only meets the edges and parts near it: a polygon
    // loaded from a file can have thousands of them
    QRectF _bounds;
    int _gridSize = 1;                   ///< bands and columns
    QList<QList<qsizetype>> _bandEdges;  ///< the ring edges that reach into each horizontal band
    QList<QList<qsizetype>> _cellParts;  ///< the parts that reach into each cell, by band then column
};

}  // namespace DrapedPolygon
