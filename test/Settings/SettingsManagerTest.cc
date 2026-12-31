#include "SettingsManagerTest.h"

#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QSettings>

#include "FlyViewSettings.h"
#include "PlanViewSettings.h"
#include "SettingsManager.h"

UT_REGISTER_TEST(SettingsManagerTest)

void SettingsManagerTest::_resetViewSettings_data()
{
    QTest::addColumn<bool>("resetFlyView");
    QTest::newRow("fly") << true;
    QTest::newRow("plan") << false;
}

void SettingsManagerTest::_resetViewSettings()
{
    QFETCH(bool, resetFlyView);
    // These two groups persist identically named Facts under separate keys.
    FlyViewSettings().geoMapCameraTilt()->setRawValue(25.0);
    PlanViewSettings().geoMapCameraTilt()->setRawValue(50.0);
    QCOMPARE(FlyViewSettings().geoMapCameraTilt()->rawValue().toDouble(), 25.0);
    QCOMPARE(PlanViewSettings().geoMapCameraTilt()->rawValue().toDouble(), 50.0);

    QSettings().remove(resetFlyView ? FlyViewSettings::settingsGroup : PlanViewSettings::settingsGroup);
    FlyViewSettings fly;
    PlanViewSettings plan;
    Fact* const reset = resetFlyView ? fly.geoMapCameraTilt() : plan.geoMapCameraTilt();
    Fact* const kept = resetFlyView ? plan.geoMapCameraTilt() : fly.geoMapCameraTilt();
    QVERIFY(reset->valueEqualsDefault());
    QCOMPARE(kept->rawValue().toDouble(), resetFlyView ? 50.0 : 25.0);
}

void SettingsManagerTest::_registerCustomGroup()
{
    SettingsManager settingsManager;
    auto* group = new PlanViewSettings(nullptr);

    settingsManager.registerCustomSettingsGroup(QStringLiteral("myCustomSettings"), group);

    QVERIFY(settingsManager.contains(QStringLiteral("myCustomSettings")));
    QCOMPARE(settingsManager.value(QStringLiteral("myCustomSettings")).value<QObject*>(), group);
    QCOMPARE(group->parent(), &settingsManager);
}

void SettingsManagerTest::_registerRejectsBuiltInAccessorCollision()
{
    SettingsManager settingsManager;
    QPointer<PlanViewSettings> group = new PlanViewSettings(nullptr);

    expectLogMessage("Utilities.SettingsManager", QtWarningMsg, QRegularExpression(QStringLiteral("collides with a built-in settings group")));
    settingsManager.registerCustomSettingsGroup(QStringLiteral("appSettings"), group);
    verifyExpectedLogMessage();

    QVERIFY(!settingsManager.contains(QStringLiteral("appSettings")));
    QVERIFY(group.isNull());  // Rejected group is deleted
}

void SettingsManagerTest::_registerRejectsDuplicateAccessor()
{
    SettingsManager settingsManager;
    auto* firstGroup = new PlanViewSettings(nullptr);
    QPointer<PlanViewSettings> secondGroup = new PlanViewSettings(nullptr);

    settingsManager.registerCustomSettingsGroup(QStringLiteral("myCustomSettings"), firstGroup);

    expectLogMessage("Utilities.SettingsManager", QtWarningMsg, QRegularExpression(QStringLiteral("already registered")));
    settingsManager.registerCustomSettingsGroup(QStringLiteral("myCustomSettings"), secondGroup);
    verifyExpectedLogMessage();

    QCOMPARE(settingsManager.value(QStringLiteral("myCustomSettings")).value<QObject*>(), firstGroup);
    QVERIFY(secondGroup.isNull());  // Rejected group is deleted
}

void SettingsManagerTest::_registerSamePointerTwiceKeepsGroupAlive()
{
    SettingsManager settingsManager;
    QPointer<PlanViewSettings> group = new PlanViewSettings(nullptr);

    settingsManager.registerCustomSettingsGroup(QStringLiteral("myCustomSettings"), group);

    expectLogMessage("Utilities.SettingsManager", QtWarningMsg, QRegularExpression(QStringLiteral("already registered")));
    settingsManager.registerCustomSettingsGroup(QStringLiteral("myCustomSettings"), group);
    verifyExpectedLogMessage();

    QVERIFY(!group.isNull());  // The stored group must not be deleted
    QCOMPARE(settingsManager.value(QStringLiteral("myCustomSettings")).value<QObject*>(), group.data());
}

void SettingsManagerTest::_registerRejectsInvalidArguments()
{
    SettingsManager settingsManager;
    QPointer<PlanViewSettings> group = new PlanViewSettings(nullptr);

    expectLogMessage("Utilities.SettingsManager", QtWarningMsg, QRegularExpression(QStringLiteral("invalid accessor name or null group")));
    settingsManager.registerCustomSettingsGroup(QString(), group);
    verifyExpectedLogMessage();
    QVERIFY(group.isNull());  // Rejected group is deleted

    expectLogMessage("Utilities.SettingsManager", QtWarningMsg, QRegularExpression(QStringLiteral("invalid accessor name or null group")));
    settingsManager.registerCustomSettingsGroup(QStringLiteral("myCustomSettings"), nullptr);
    verifyExpectedLogMessage();

    QVERIFY(!settingsManager.contains(QStringLiteral("myCustomSettings")));
}

void SettingsManagerTest::_registerRejectsInvalidQmlIdentifier()
{
    SettingsManager settingsManager;

    const QStringList badAccessors = {
        QStringLiteral("3DSettings"),
        QStringLiteral("my-settings"),
        QStringLiteral("MySettings"),
        QStringLiteral("my settings"),
    };
    for (const QString& accessor : badAccessors) {
        QPointer<PlanViewSettings> group = new PlanViewSettings(nullptr);
        expectLogMessage("Utilities.SettingsManager", QtWarningMsg, QRegularExpression(QStringLiteral("invalid accessor name or null group")));
        settingsManager.registerCustomSettingsGroup(accessor, group);
        verifyExpectedLogMessage();
        QVERIFY2(!settingsManager.contains(accessor), qPrintable(accessor));
        QVERIFY2(group.isNull(), qPrintable(accessor));  // Rejected group is deleted
    }
}
