#include "NTRIPSettingsUITest.h"

#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

#include "NTRIPSettings.h"
#include "SettingsManager.h"

UT_REGISTER_TEST(NTRIPSettingsUITest, TestLabel::Integration)

void NTRIPSettingsUITest::init()
{
    UnitTest::init();

    // Every Fact a test changes is saved here, so cleanup() restores it for the next test.
    _settings = std::make_unique<TestFixtures::SettingsFixture>();
    NTRIPSettings* ntrip = SettingsManager::instance()->ntripSettings();
    _settings->setFactValue(ntrip->ntripServerConnectEnabled(), false);
    _settings->setFactValue(ntrip->ntripServerHostAddress(), QString());
    _settings->setFactValue(ntrip->ntripUseTls(), false);
    _settings->setFactValue(ntrip->ntripAllowSelfSignedCerts(), false);
}

void NTRIPSettingsUITest::cleanup()
{
    QmlUITestBase::cleanup();
    _settings.reset();
}

bool NTRIPSettingsUITest::_navigateToNtripPage()
{
    return openSettingsPage(QStringLiteral("RTK Corrections"));
}

void NTRIPSettingsUITest::_testControlsGated()
{
    startUI();
    if (QTest::currentTestFailed()) {
        return;
    }

    QVERIFY(_navigateToNtripPage());
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("settingsTextField_ntripServerHostAddress")), "Host field not found on NTRIP page");
    NTRIPSettings* ntrip = SettingsManager::instance()->ntripSettings();

    QVERIFY(verifyEnabled(QStringLiteral("ntripConnectButton"), false, QStringLiteral("empty host")));
    QVERIFY(verifyEnabled(QStringLiteral("ntripBrowseButton"), false, QStringLiteral("empty host")));
    ntrip->ntripServerHostAddress()->setRawValue(QStringLiteral("caster.example.com"));
    QVERIFY(verifyEnabled(QStringLiteral("ntripConnectButton"), true, QStringLiteral("host set")));
    QVERIFY(verifyEnabled(QStringLiteral("ntripBrowseButton"), true, QStringLiteral("host set")));

    QVERIFY(verifyEnabled(QStringLiteral("settingsCheckBox_ntripAllowSelfSignedCerts"), false, QStringLiteral("TLS off")));
    ntrip->ntripUseTls()->setRawValue(true);
    QVERIFY(verifyEnabled(QStringLiteral("settingsCheckBox_ntripAllowSelfSignedCerts"), true, QStringLiteral("TLS on")));

    QVERIFY(verifyEnabled(QStringLiteral("settingsCheckBox_ntripRequireVehicle"), true, QStringLiteral("vehicle policy")));
    QVERIFY(verifyEnabled(QStringLiteral("settingsTextField_ntripDataCapMB"), true, QStringLiteral("download limit")));
    QVERIFY(verifyEnabled(QStringLiteral("ntripSavedCasterSave"), false, QStringLiteral("empty profile name")));
    QVERIFY(verifyEnabled(QStringLiteral("ntripFailoverSwitch"), true, QStringLiteral("failover")));

    stopUI();
}
