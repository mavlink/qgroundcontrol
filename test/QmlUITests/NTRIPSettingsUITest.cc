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

    NTRIPSettings* ntrip = SettingsManager::instance()->ntripSettings();
    ntrip->ntripServerConnectEnabled()->setRawValue(false);
    ntrip->ntripServerHostAddress()->setRawValue(QString());
    ntrip->ntripUseTls()->setRawValue(false);
    ntrip->ntripAllowSelfSignedCerts()->setRawValue(false);
}

bool NTRIPSettingsUITest::_navigateToNtripPage()
{
    return openSettingsPage(QStringLiteral("RTK Corrections"));
}

void NTRIPSettingsUITest::_testControlsGated()
{
    QVERIFY_NO_FAILURE(startUI());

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
