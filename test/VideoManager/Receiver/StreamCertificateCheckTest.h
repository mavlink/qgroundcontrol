#pragma once

#include "UnitTest.h"

/// How StreamCertificateCheck reaches the server. VideoReceiverContractTest checks how it judges the certificate.
class StreamCertificateCheckTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testPassesOverSystemProxy();
};
