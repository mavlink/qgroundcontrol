#include "SuiteWarningProbe.h"

#include <QtCore/QRegularExpression>

#include "QGCLoggingCategory.h"

#ifndef QGC_PORTABLE_TEST
#include "AppSettings.h"
#include "SettingsManager.h"
#endif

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
void SettingsLeakProbe::_keepChanged()
{
    Fact* const muted = SettingsManager::instance()->appSettings()->audioMuted();
    const bool changed = !muted->rawValue().toBool();
    muted->setRawValue(changed);
    connect(muted, &Fact::rawValueChanged, this, [muted, changed]() { muted->setRawValue(changed); });
}

UT_REGISTER_TEST_STANDALONE(SettingsLeakProbe)
UT_REGISTER_TEST_STANDALONE(SuiteWarningProbe)
#endif
