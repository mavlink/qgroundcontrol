#pragma once

#include "UnitTest.h"

/// Fails on purpose: it logs a warning before and after its only test function, which passes. CTest runs it to check that
/// cleanupTestCase() reports both.
class SuiteWarningProbe : public UnitTest
{
    Q_OBJECT

protected slots:
    void initTestCase() override;
    void cleanupTestCase() override;

private slots:
    void _passes();
};
