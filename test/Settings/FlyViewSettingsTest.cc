#include "FlyViewSettingsTest.h"

#include "FlyViewSettings.h"
#include "SettingsManager.h"

void FlyViewSettingsTest::_defaults()
{
    FlyViewSettings* const settings = SettingsManager::instance()->flyViewSettings();
    QVERIFY(settings);

    // Debug chrome must be off by default
    Fact* const geoMapDebugUI = settings->geoMapDebugUI();
    QVERIFY(geoMapDebugUI);
    QCOMPARE(geoMapDebugUI->rawValue().toBool(), false);

    // Force arm bypasses pre-arm checks; it must be opt-in
    Fact* const allowForceArm = settings->allowForceArm();
    QVERIFY(allowForceArm);
    QCOMPARE(allowForceArm->rawValue().toBool(), false);
    QVERIFY(settings->userVisible());
}

UT_REGISTER_TEST(FlyViewSettingsTest, TestLabel::Unit)
