#pragma once

#include "BaseClasses/VehicleTestManualConnect.h"

class FTPManagerTest : public VehicleTestNoInitialConnect
{
    Q_OBJECT

private slots:
    void _testDownloadUri_data();
    void _testDownloadUri();
    void _performSizeBasedTestCases_data();
    void _performSizeBasedTestCases();
    void _testLostPackets();
    void _testListDirectory_data();
    void _testListDirectory();
    void _testListDirectoryWithTime();
    void _testListDirectoryWithTimeFallback_data();
    void _testListDirectoryWithTimeFallback();
    void _testListDirectoryWithTimeFailAfterSupported();
    void _testLateDirectoryReply();
    void _testCancelBeforeReply_data();
    void _testCancelBeforeReply();
    void _testUpload();
    void _testFailedDownloadResetsSession();
    void _testDownloadClearsStaleSession();
    void _testDownloadProceedsWhenResetUnanswered();
    void _testDownloadResumesAfterSessionExpiredInBurst();
    void _testCancelDownloadIsImmediate();
    void _testCancelDownloadBeforeOpen();
    void _testDownloadSurvivesRepeatedBurstStalls();
    void _testInvalidUriDoesNotBlockNextOperation();
    void _testDownloadLocalNameIsBasename_data();
    void _testDownloadLocalNameIsBasename();
    void _testDownloadRejectsMissingDestination();
    void _testTempFileDownloadsHaveTheirOwnFile();
};

class FTPManagerLinkTest : public VehicleTestManualConnect
{
    Q_OBJECT

private slots:
    void cleanup() override;
    void _testUnfinishedDownloadIsRemovedWithVehicle();
    void _testDownloadResumesAfterSessionExpiredInFill();
    void _testLateBurstPacketIsKept_data();
    void _testLateBurstPacketIsKept();
    void _testReadChunkSizeFollowsLinkType_data();
    void _testReadChunkSizeFollowsLinkType();
    void _testReadChunkSizeShrinksWhenRadioDetectedMidDownload();
};
