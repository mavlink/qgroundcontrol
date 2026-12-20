#pragma once

#include <functional>

#include "VehicleConfigUITestBase.h"

class FirmwareUpgradeController;

/// Drives the Firmware page through its steps. The controller is put into the states which a real bootloader would bring it
/// to, as there is none to talk to.
class FirmwareUpgradeUITest : public VehicleConfigUITestBase
{
    Q_OBJECT

private slots:
    void _devicesAreListed();
    void _releaseIsInstalled();
    void _failureSaysWhatToDo_data();
    void _failureSaysWhatToDo();
    void _developmentBuildNeedsConfirmation();
    void _sharedBoardIdNeedsChoice();
    void _releaseNotesFollowVersion();
    void _rejectedFileCanBeReplaced();
    void _updateBlocksNavigation();
    void _messageClosesDuringUpdate();
    void _closingAppDuringUpdateAsks();
    void _selectingPageAgainKeepsIt();
    void _cancelRestoresAutoDisconnect();
    void _failedUpdateFindsNewPort();
    void _cancelResetsChoice();
    void _radioSkipsChoose();
    void _unknownRadioSaysWhy();
    void _otherFileVersionIsShown();

private:
    /// Opens the Firmware page with a PX4 vehicle connected, then runs the test on it
    void _runOnPage(const std::function<void(FirmwareUpgradeController*)>& test);
    /// Chooses the only device on the page and has its bootloader answer
    void _connectBoard(FirmwareUpgradeController* controller);
    /// Stands in for the end of the download
    void _prepareFirmware(FirmwareUpgradeController* controller);
    bool _verifyTitle(const QString& callout, const QString& title);
};
