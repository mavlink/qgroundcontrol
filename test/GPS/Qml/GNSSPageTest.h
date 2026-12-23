#pragma once

#include "UnitTest.h"

class GNSSPageTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _chartsReceiverHistory();
    void _choosesReceiverInUse();
    void _showsSatellitesOfReceiver();
    void _opensAtSatellites();
    void _deletesRecordings();
};
