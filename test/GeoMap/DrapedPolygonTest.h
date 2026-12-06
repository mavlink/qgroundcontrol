#pragma once

#include "UnitTest.h"

class DrapedPolygonTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _areaIsThePolygonOnTheSurface_data();
    void _areaIsThePolygonOnTheSurface();
    void _outlineBendsWhereTheSurfaceDoes();
    void _outlineSpansGroundWithoutSurface();
    void _geometryDrapesOverTheRenderedSurface();
    void _geometryRebuildsOnlyWhenItsSurfaceChanges();
    void _outlineFollowsTheTerrainBeyondTheSurface();
};
