#pragma once

#include "UnitTest.h"

class FirmwareUpgradeControllerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _binImageSizeMustBeMultipleOf4();
    void _emptyFirmwareUrlCancelsUpgrade();
    void _radioSkipsFirmwareChoice();
    void _flashPortSuspendsConnectionsAgain();
    void _failedFirmwareKeepsBoard();
    void _releasesFollowStack();
    void _sharedNamesShowPlatform();
    void _radioFirmwareNeedsRadio();
    void _portsReportedWhenChanged();
    void _singleFirmwareModeUsesItsUrl();
    void _flashStatesFollowWorker();
    void _failedFlashReportsStateAndReason();
    void _cancelIsNotFailure();
    void _cancelledDeviceIsIgnored();
    void _metaDataCachedAfterFlash();
    void _replugEndsIgnoring();
    void _macPortIsListedOnce();
    void _missingDeviceIsNotErased();
    void _eraseFailureIsNotCompletion();
    void _bootloaderIsReleased();
};
