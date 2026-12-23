#pragma once

#include "UnitTest.h"

class VideoStreamResolverTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testResolve_data();
    void _testResolve();
    void _testStreamSettingsPassThrough();
    void _testTrustedCertificate_data();
    void _testTrustedCertificate();
    void _testDisplayConfig_data();
    void _testDisplayConfig();
    void _testForcedAspectRatio_data();
    void _testForcedAspectRatio();
    void _testRotation_data();
    void _testRotation();
    void _testNetworkSources_data();
    void _testNetworkSources();
};
