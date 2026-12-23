#pragma once

#include "UnitTest.h"

/// The receiver settings and status panels of the GNSS Receiver settings page, loaded outside the main window.
class GPSReceiverSettingsTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _surveySaveWorkflow();
    void _surveySavedAsSite();
    void _replaceSiteFromSurvey();
    void _namedSurveyRollback();
    void _baseSitePicker();
    void _baseSiteSelectionOnOpen();
    void _baseSiteSelectionAcrossPanels();
    void _fixedBaseEcef();
    void _typingEcef();
    void _pasteEcef_data();
    void _pasteEcef();
    void _ecefPreview_data();
    void _ecefPreview();
    void _baseSitePreviewAndReplacement();
    void _cancelSiteConfirmation_data();
    void _cancelSiteConfirmation();
    void _surveyProgress_data();
    void _surveyProgress();
    void _surveyProgressFitsDrawer();
    void _surveyResult();
    void _surveyRestartDuringCompletion();
    void _surveyCompletePrompt();
    void _surveyPositionReplaced();
    void _surveySaveFromObserver();
    void _surveySaveReentry();
    void _saveIdenticalSurvey_data();
    void _saveIdenticalSurvey();
    void _surveySaveOwnership();
    void _surveyDecision();
    void _siteAveraging();
    void _errorShownWithStatus();
    void _connectionDetails();
    void _copyConnectionDetails();
    void _unstableConnectionWarning();
    void _reconnectingOffersDisconnect();
    void _tcpConnectionFields();
    void _roleSelectsFields();
    void _automaticManufacturer();
    void _automaticOffersQuectelConsent();
    void _correctionConstellations();
    void _correctionOutputWarning();
    void _correctionUse();
    void _compactCorrectionsToggle();
    void _consentIsOneUse();
    void _warningWidth_data();
    void _warningWidth();
    void _serialSelectionTracksFacts();
    void _horizontalAccuracyLabel();
    void _recordsReceiverData();
};
