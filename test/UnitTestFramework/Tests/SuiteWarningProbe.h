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

#ifndef QGC_PORTABLE_TEST
/// A listener undoes every attempt to restore a setting.
class SettingsLeakProbe : public UnitTest
{
    Q_OBJECT

private slots:
    void _keepChanged();
};
#endif
