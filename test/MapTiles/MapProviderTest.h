#pragma once

#include "UnitTest.h"

class MapProviderTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testProviderLayerUrls_data();
    void _testProviderLayerUrls();
    void _testLabelsAreInTheLanguageOfQGC_data();
    void _testLabelsAreInTheLanguageOfQGC();
    void _testGetImageFormatPng();
    void _testGetImageFormatJpeg();
    void _testGetImageFormatGif();
    void _testGetImageFormatWebp();
    void _testGetImageFormatUnknownBodyIsNotNamed();
    void _testGetImageFormatTooSmall();
    void _testLong2tileXZoom0();
    void _testLong2tileXZoom1();
    void _testLong2tileXNegative();
    void _testLong2tileXBoundary180();
    void _testLat2tileYEquator();
    void _testLat2tileYNorthern();
    void _testLat2tileYPoles();
    void _testGetTileCountSingleTile();
    void _testGetTileCountMultipleTiles();
    void _testGetTileCountSizeMatchesAvg();
    void _testQuadKeyLevel1();
    void _testQuadKeyLevel3();
    void _testQuadKeyLevel0();
    void _testGetServerNumBasic();
    void _testGetServerNumWrap();
    void _testGettersReturnConstructorValues();
    void _testMaximumZoom_data();
    void _testMaximumZoom();
    void _testElevationMaximumZoom();
    void _testNoUrlWithoutTheUsersAccess();
    void _testTileHashNamesTheSource();
    void _testOfflineTileSetsAreOfMapsThatAllowThem();
    void _testMapsOfKnownSourcesHaveACredit();
    void _testRequestIdentity_data();
    void _testRequestIdentity();
    void _testTileUrlScheme_data();
    void _testTileUrlScheme();
    void _testTileIsNoPlaceholder();
};
