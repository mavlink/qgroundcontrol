#pragma once

#include "UnitTest.h"

class TCPLinkTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _socketOptions();
    void _reportsUnsentBytes();
};
