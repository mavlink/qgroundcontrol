#pragma once

#include "UnitTest.h"

class UnitsSettingsTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _setSystemOfUnits_data();
    void _setSystemOfUnits();
    void _localeDefaultsMatchSystemOfUnits();
};
