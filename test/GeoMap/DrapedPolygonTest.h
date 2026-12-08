#pragma once

#include "UnitTest.h"

class DrapedPolygonTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _areaIsThePolygonOnTheSurface_data();
    void _areaIsThePolygonOnTheSurface();
    void _openPathIsItsLineOnTheSurface_data();
    void _openPathIsItsLineOnTheSurface();
    void _outlineBendsWhereTheSurfaceDoes();
    void _outlineGoesAroundEachHole();
    void _outlineSpansGroundWithoutSurface();
    void _geometryDrapesOverTheRenderedSurface_data();
    void _geometryDrapesOverTheRenderedSurface();
    void _wideRingDrapesOnTheViewedCopy();
    void _fullWorldOutlineStaysOnTheViewedCopy();
    void _geometryRebuildsOnlyWhenItsSurfaceChanges();
    void _outlineFollowsTheTerrainBeyondTheSurface();
};
