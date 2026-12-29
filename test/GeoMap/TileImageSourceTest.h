#pragma once

#include "UnitTest.h"

class TileImageSourceTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _tileDelivered();
    void _cancelledRequestSilent();
    void _multipleRequestsIndependent();
    void _unknownProviderFails();
    void _networkFallbackDeliversAndCaches();
    void _networkErrorFails_data();
    void _networkErrorFails();
    void _fetchesWaitWhileTheServerWantsNoRequests();
    void _networkEmptyBodyFails();
    void _networkGarbageBodyFailsAndNotCached();
    void _tileWithoutImageryShowsCoarserTile_data();
    void _tileWithoutImageryShowsCoarserTile();
    void _mapWithoutServerShowsOnlyItsCachedTiles_data();
    void _mapWithoutServerShowsOnlyItsCachedTiles();
    void _imageWithinStaysInsideTheImage();
    void _tilesWithoutImageryAreForgottenBeyondLimit();
    void _tilesWithinOneCoarserTileShareItsFetch();
    void _cachedUnusableTileFallsBackToNetwork();
    void _cachedPlaceholderShowsCoarserTile();
    void _tileWithoutUrlFailsWithoutARequest();
    void _cancelledDownloadIsKept();
    void _downloadsWaitTheirTurn();
};
