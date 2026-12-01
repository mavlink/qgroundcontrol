#pragma once

#include <memory>

#include "ScriptedTerrainDataMonitor.h"
#include "TerrainTest.h"

class TerrariumTileFetcherTest : public TerrainTest
{
    Q_OBJECT

private slots:
    void _deliversFlatRegionHeights();
    void _deliversSlopeRegionHeights();
    void _patchSamplingMatchesFieldSampling();
    void _coarseZoomDeliversRealTerrain();
    void _deepZoomSamplesAncestorTile();
    void _cancelPreventsDelivery();
    void _invalidGridSizeFails();
    void _oversizeGridSizeFails();
    void _invalidKeyFails();
    void _networkFallbackDeliversAndCaches();
    void _networkFetchWaitsForTheDataVersionCheck_data();
    void _networkFetchWaitsForTheDataVersionCheck();
    void _networkErrorFails();
    void _networkGarbageBodyFailsAndNotCached();
    void _networkWrongSizeImageFailsAndNotCached();
    void _cachedUnusableTileFallsBackToNetwork();
    void _duplicateRequestsShareOneFetch();
    void _cancelOneWaiterKeepsSharedFetchAlive();
    void _cancelDestroysAbortedReply();
    void _cancelledFetchDoesNotReachTheNetwork_data();
    void _cancelledFetchDoesNotReachTheNetwork();
    void _downloadsDoNotWaitTheirTurn();
    void _staleCancelledReplyDoesNotFailNewRequest();
    void _tileRequestPopulatesField();
    void _deepZoomTileRequestFetchesAncestor();
    void _duplicateTileRequestsShareOneFetch();
    void _heldTileNotRefetched();
    void _tileFetchFailureLeavesFieldIntact();
    void _fieldRequestKeepsFetchAliveAfterCancel();
    void _tileRequestGuards();
    void _fineTileHeldUntilAnchorsArrive_data();
    void _fineTileHeldUntilAnchorsArrive();
    void _edgePatchKeepsItsHeightsWhereNoDataLiesBeyond_data();
    void _edgePatchKeepsItsHeightsWhereNoDataLiesBeyond();

private:
    /// A monitor whose check succeeded, as some time after startup: the network may be used
    ScriptedTerrainDataMonitor* _checkedDataMonitor()
    {
        if (!_dataMonitor) {
            _dataMonitor = std::make_unique<ScriptedTerrainDataMonitor>();
        }
        if (!_dataMonitor->versionChecked()) {
            _dataMonitor->succeedCheck();
        }
        return _dataMonitor.get();
    }

    // Created on first use: test classes are constructed before the application, which the monitor's
    // network manager needs
    std::unique_ptr<ScriptedTerrainDataMonitor> _dataMonitor;
};
