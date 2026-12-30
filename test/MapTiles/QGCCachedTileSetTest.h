#pragma once

#include "UnitTest.h"

class QGCCachedTileSetTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testConstructorSetsName();
    void _testDefaultPropertyValues();
    void _testSetMapTypeStr();
    void _testSetCoordinates();
    void _testSetZoomAndMetadata();
    void _testSetTotalTileCountEmitsSignal();
    void _testSetTotalTileSizeEmitsSignal();
    void _testSetSavedCountAndSizeEmitSignals();
    void _testSetUniqueCountAndSizeEmitSignals();
    void _testSetNameEmitsSignal();
    void _testSetStateEmitsSignals();
    void _testSetterNoSignalOnSameValue();
    void _testCompleteWhenDefaultSet();
    void _testCompleteWhenAllSaved();
    void _testSetSelectedEmitsSignal();
    void _testPendingTileIsRequestedFromItsOwnProvider();
    void _testSetOfAMapThatForbidsDownloadsStartsNone();
    void _testDownloadWaitsForTheDataVersionCheck_data();
    void _testDownloadWaitsForTheDataVersionCheck();
    void _testUnusableTileIsCountedAsAnError_data();
    void _testUnusableTileIsCountedAsAnError();
    void _testCancelBeforeTheTileListArrivesEndsTheDownload();
    void _testCancelAbortsOutstandingReplies();
    void _testResumedDownloadAsksForEachTileOnce();
    void _testTileIsSavedAsOneOfTheSourceItWasAskedFrom();
    void _testFailedTileIsAskedForAgain_data();
    void _testFailedTileIsAskedForAgain();
    void _testSetIsCompleteWithoutTheTilesTheServerDoesNotHave();
    void _testOnlyMissingTilesLeftToDownload_data();
    void _testOnlyMissingTilesLeftToDownload();
    void _testDownloadEndsWithoutTileAddresses_data();
    void _testDownloadEndsWithoutTileAddresses();
    void _testDownloadStopsWhenTheConnectionIsLost();
    void _testDownloadStopsWhenTilesCannotBeSaved_data();
    void _testDownloadStopsWhenTilesCannotBeSaved();
    void _testDownloadWaitsWhileTheServerWantsNoRequests_data();
    void _testDownloadWaitsWhileTheServerWantsNoRequests();
};
