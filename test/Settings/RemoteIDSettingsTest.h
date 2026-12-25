#pragma once

#include "UnitTest.h"

class RemoteIDSettingsTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _euValidatorValidation_data();
    void _euValidatorValidation();
    void _euValidatorAcceptsNoOpRecommit();
    void _euStoreSanitizes();
    void _validForRegionFollowsRegionFacts();
    void _regionSwitchPreservesPerRegionIDs();
    void _operatorIDValidForRegionSignalEmittedOncePerTransition();
    void _basicIDValidRequiresAllFields();
    void _basicIDValidSignalEmittedOncePerTransition();
    void _euRegionForcesSendOperatorID();
    void _faaRegionForcesLiveLocation();
    void _unsupportedTakeoffLocationBecomesLive();
    void _legacyOperatorIDMigration();
};
