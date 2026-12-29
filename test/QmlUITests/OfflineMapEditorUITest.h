#pragma once

#include "OfflineMapUITestBase.h"

/// UI tests for the offline maps tile set editor's Add New Set mode: the shared-view contract,
/// the download definition controls (name, zoom sliders, elevation), the download itself, and the
/// north-locked pan/zoom-only map with its scale and zoom previews.
class OfflineMapEditorUITest : public OfflineMapUITestBase
{
    Q_OBJECT

private slots:
    void _addNewSetOpensAtSharedViewWithoutSavingIt();
    void _addNewSetTileCountFollowsControls();
    void _addNewSetOnlySavesZoomLevelsTheUserChose();
    void _addNewSetIsOfAMapThatCanBeDownloaded();
    void _addNewSetTooManyTilesBlocksDownload();
    void _addNewSetDuplicateNameRejected();
    void _addNewSetDownloadCreatesCompleteSet();
    void _editorMapNorthLockedPanZoomOnly();
    void _editorMapScaleBecomesValid();
    void _zoomPreviewsTrackMainMapAndHide();
    void _mapBlocksPointerEventsFromItemsBehind();
};
