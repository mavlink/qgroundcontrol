#pragma once

#include "UnitTest.h"

/// When SessionVideoReceiver opens, fails and replaces a session, on a clock the test moves and a backend that plays
/// nothing.
class SessionVideoReceiverTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testSilentSession_data();
    void _testSilentSession();
    void _testLostStream_data();
    void _testLostStream();
    void _testListensAgainWithoutBackoff();
    void _testSilentCertificateCheck();
};
