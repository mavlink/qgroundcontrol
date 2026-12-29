#pragma once

#include "OfflineMapUITestBase.h"

/// UI tests for the offline maps tile set editor's info mode on existing sets: the region and
/// counts shown for a set, renaming, deleting with confirmation, resuming a partial download, the
/// default tile set's special display, and an elevation set keeping the regular map imagery.
class OfflineMapSetInfoUITest : public OfflineMapUITestBase
{
    Q_OBJECT

private slots:
    void _setInfoShowsRegionZoomAndCounts();
    void _setInfoBoundaryWiderThan180();
    void _setInfoRenamePersists();
    void _setInfoDeleteRemovesSet_data();
    void _setInfoDeleteRemovesSet();
    void _setInfoResumeDownloadCompletes();
    void _setShowsThatItsDownloadWaitsForTheServer();
    void _setOfAMapThatForbidsDownloadsCanOnlyBeDeleted();
    void _defaultSetInfo();
    void _errorOpensOneDialogOverTheEditor();
    void _setCannotBeEditedDuringImport();
    void _elevationSetKeepsImagery();
};
