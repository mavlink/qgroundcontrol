#pragma once

#include "PortableTest.h"

class BackgroundJobTest : public PortableTest
{
    Q_OBJECT

private slots:
    void _reportsProgressAndResult();
    void _cancelledWhileRunning();
    void _deletedWhileRunning();
    void _callbackDeletesContext();
    UT_PARAMETERIZED_TEST(_endedWithoutCallback);
};
