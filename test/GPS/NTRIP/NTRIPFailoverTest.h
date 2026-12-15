#pragma once

#include "NTRIP/Support/NTRIPTestBase.h"

class NTRIPFailoverTest : public GPSTest::NTRIPTestBase
{
    Q_OBJECT

private slots:
    void _correctionLossDuringFailover();
    void _removedBackupCannotStartDuringDebounce();
    void _removedBackupCannotFinishHandshake();
    void _duplicateBackupsShareRejections();
    void _failoverGoesOnAfterThreeFailures_data();
    void _failoverGoesOnAfterThreeFailures();
    void _failoverLeavesAWrongLoginToTheUser();
    void _failoverLeavesOutASavedCasterThatRefuses();
    void _failoverTakesOnlyCastersItCanUse_data();
    void _failoverTakesOnlyCastersItCanUse();
    void _equivalentCasterAddresses_data();
    void _equivalentCasterAddresses();
    void _failoverDropsAnotherCastersRetryAfter_data();
    void _failoverDropsAnotherCastersRetryAfter();
    void _retryAfterSurvivesFailover();
    void _retryAfterSurvivesResuming_data();
    void _retryAfterSurvivesResuming();
    void _unrelatedChangesKeepBackup();
    void _failoverStartsAgainFromTheEnteredCaster_data();
    void _failoverStartsAgainFromTheEnteredCaster();
};
