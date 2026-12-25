#pragma once

#include "UnitTest.h"

/// Receiver settings migrations and saved RTK base sites.
class RTKSettingsTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _autoConnectMigration();
    void _nmeaInputBecomesPassiveReceiver_data();
    void _nmeaInputBecomesPassiveReceiver();
    void _configuredReceiverKeepsSettings();
    void _manufacturerMigration_data();
    void _manufacturerMigration();
    void _baseSitesLoad_data();
    void _baseSitesLoad();
    void _baseSitesSaveAndRemove();
    void _invalidBaseSite_data();
    void _invalidBaseSite();
    void _baseSiteBecomesFixedPosition();
    void _baseSiteRollback();
};
