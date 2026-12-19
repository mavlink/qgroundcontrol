#pragma once

#include "UnitTest.h"

class FirmwareCatalogTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _compareVersions_data();
    void _compareVersions();
    void _px4LatestVersions_data();
    void _px4LatestVersions();
    void _px4BadReleasesKeepVersions_data();
    void _px4BadReleasesKeepVersions();
    void _px4AndRadioUrls();
    void _arduPilotFailureEndsDownload_data();
    void _arduPilotFailureEndsDownload();
    void _arduPilotEntries();
    void _arduPilotSharedBoardId();
    void _arduPilotVersionForCommit();
    void _px4ReleaseNotes();
    void _arduPilotNotesForVersion_data();
    void _arduPilotNotesForVersion();
    void _arduPilotNotesPerVehicle();
    void _arduPilotNotesFailure_data();
    void _arduPilotNotesFailure();
};
