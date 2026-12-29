#pragma once

#include "UnitTest.h"

class MapSuppliersTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testSuppliersOfTheViewAreNamed_data();
    void _testSuppliersOfTheViewAreNamed();
    void _testListIsFetchedAgainAfterAFailure_data();
    void _testListIsFetchedAgainAfterAFailure();
};
