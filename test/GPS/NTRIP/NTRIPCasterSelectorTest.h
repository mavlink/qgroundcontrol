#pragma once

#include "UnitTest.h"

class NTRIPCasterSelectorTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _onlyUsableCastersTaken_data();
    void _onlyUsableCastersTaken();
    void _equivalentCasterAddresses_data();
    void _equivalentCasterAddresses();
};
