#pragma once

#include "UnitTest.h"

class MockLinkTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _apmParamFileIsNewestSetNotNewerThanFirmware_data();
    void _apmParamFileIsNewestSetNotNewerThanFirmware();
    void _apmParamSetVersionsLoadTheirOwnSet_data();
    void _apmParamSetVersionsLoadTheirOwnSet();
    void _rtkFixFollowsCorrections();
    void _rtkFixNeedsUsableCorrections_data();
    void _rtkFixNeedsUsableCorrections();
};
