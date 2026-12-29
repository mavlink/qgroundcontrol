#pragma once

#include "PortableTest.h"

/// Fails on purpose: it logs a warning before and after its only test function, which passes. CTest runs it on the
/// application's harness and on the portable one to check that cleanupTestCase() reports both.
class SuiteWarningProbe : public PortableTest
{
    Q_OBJECT

protected slots:
    void initTestCase() override;
    void cleanupTestCase() override;

private slots:
    void _passes();
};
