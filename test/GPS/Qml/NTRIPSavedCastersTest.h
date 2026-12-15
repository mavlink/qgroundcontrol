#pragma once

#include "NTRIP/Support/NTRIPTestBase.h"

/// The Saved Casters group of the RTK Corrections page: saving the caster that is entered, using and deleting a
/// saved one, and what it says when it cannot.
class NTRIPSavedCastersTest : public GPSTest::NTRIPTestBase
{
    Q_OBJECT

private slots:
    void _savesAndUsesTheEnteredCaster();
    void _usingWaitsForADisconnect();
    void _saveSaysWhenItCannot();
    void _confirmReplacement();
    void _priorityAndEligibility();
    void _invalidPinShowsUseFailure();
    void _activeBackupFollowsConnection();
    void _failoverSwitchSetsTheSetting();
};
