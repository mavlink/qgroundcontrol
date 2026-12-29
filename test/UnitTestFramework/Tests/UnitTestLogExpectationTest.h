#pragma once

#include "UnitTest.h"

/// Tests for UnitTest log expectation helpers.
class UnitTestLogExpectationTest : public UnitTest
{
    Q_OBJECT

protected slots:
    void initTestCase() override;
    void cleanup() override;

private slots:
    void _testIgnoredMessageAfterCleanup();
    void _testExpectVerifySingleMessage();
    void _testExpectVerifyCategoryScopedMessage();
    void _testExpectVerifyMultipleMessagesInOrder();
    void _testExpectVerifyDuplicatePatternMessages();
    void _testIgnoreLogMessagePersistentSuppression();

private:
    bool _logAfterCleanup = false;
};
