#pragma once

#include "UnitTest.h"

class RTCMCasterTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _answersRequests_data();
    void _answersRequests();
    void _streamsToEveryClient();
    void _dropsUnresponsiveClients();
    void _limitsClients();
};
