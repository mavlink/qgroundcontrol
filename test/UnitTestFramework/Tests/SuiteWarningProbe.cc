#include "SuiteWarningProbe.h"

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(SuiteWarningProbeLog, "Test.SuiteWarningProbe")

void SuiteWarningProbe::initTestCase()
{
    UnitTest::initTestCase();
    qCWarning(SuiteWarningProbeLog) << "from initTestCase";
}

void SuiteWarningProbe::cleanupTestCase()
{
    qCWarning(SuiteWarningProbeLog) << "from cleanupTestCase";
    UnitTest::cleanupTestCase();
}

void SuiteWarningProbe::_passes()
{
    QVERIFY(true);
}

UT_REGISTER_TEST_STANDALONE(SuiteWarningProbe)
