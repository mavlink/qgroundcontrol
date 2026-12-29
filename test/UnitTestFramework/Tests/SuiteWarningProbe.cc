#include "SuiteWarningProbe.h"

#include <QtCore/QRegularExpression>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(SuiteWarningProbeLog, "Test.SuiteWarningProbe")

void SuiteWarningProbe::initTestCase()
{
    PortableTest::initTestCase();
    qCWarning(SuiteWarningProbeLog) << "from initTestCase";
}

void SuiteWarningProbe::cleanupTestCase()
{
    qCWarning(SuiteWarningProbeLog) << "from cleanupTestCase";
    PortableTest::cleanupTestCase();
}

void SuiteWarningProbe::_passes()
{
    // A row's ignore must cover neither the earlier setup warning nor the later teardown warning.
    ignoreLogMessage("Test.SuiteWarningProbe", QtWarningMsg, QRegularExpression(QStringLiteral("^from (init|cleanup)TestCase$")));
}

#ifdef QGC_PORTABLE_TEST
QGC_REGISTER_PORTABLE_TEST(SuiteWarningProbe)
#else
UT_REGISTER_TEST_STANDALONE(SuiteWarningProbe)
#endif
