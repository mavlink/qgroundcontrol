#include "NTRIPSavedCastersTest.h"

#include <memory>

#include <QtQuick/QQuickItem>

#include "Fact.h"
#include "Fixtures/RAIIFixtures.h"
#include "GPSSettingsBindings.h"
#include "NTRIPManager.h"
#include "NTRIPSettings.h"
#include "SettingsManager.h"
#include "Support/GPSQmlTestHelpers.h"

namespace {

/// The application's NTRIP settings with a caster entered, the connection off and no saved casters, restored when
/// the fixture ends.
struct EnteredCaster
{
    TestFixtures::SettingsFixture saved;
    NTRIPSettings* settings = SettingsManager::instance()->ntripSettings();

    EnteredCaster()
    {
        saved.setFactValue(settings->ntripServerConnectEnabled(), false);
        saved.setFactValue(settings->ntripServerHostAddress(), QStringLiteral("field.example.com"));
        saved.setFactValue(settings->ntripServerPort(), 2101);
        saved.setFactValue(settings->ntripUsername(), QStringLiteral("field-user"));
        saved.setFactValue(settings->ntripPassword(), QStringLiteral("field-secret"));
        saved.setFactValue(settings->ntripMountpoint(), QStringLiteral("FIELD"));
        saved.setFactValue(settings->ntripUseTls(), false);
        saved.setFactValue(settings->ntripAllowSelfSignedCerts(), false);
        saved.setFactValue(settings->ntripPinnedCertificate(), QString());
        saved.setFactValue(settings->ntripSavedCasters(), QString());
        saved.setFactValue(settings->ntripFailoverEnabled(), false);
    }

    QString host() const { return settings->ntripServerHostAddress()->rawValue().toString(); }
};

/// The Saved Casters group inside @a window; null on failure, with the reason in lastError().
std::unique_ptr<QObject> createGroup(GPSTest::QmlEngine& engine, const GPSTest::QmlWindowFixture& window)
{
    return engine.create(GPSTest::sourceQmlUrl(QStringLiteral("GPS/Qml/NTRIPSavedCasters.qml")),
                         {{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())}, {QStringLiteral("width"), 600}});
}

QQuickItem* part(const std::unique_ptr<QObject>& group, const char* name)
{
    return group->findChild<QQuickItem*>(QString::fromLatin1(name));
}

/// Presses the button @a name of @a group; false while it cannot be pressed.
bool press(const std::unique_ptr<QObject>& group, const char* name)
{
    QQuickItem* const button = part(group, name);
    return button && button->isVisible() && button->isEnabled() && QMetaObject::invokeMethod(button, "click");
}

bool shown(const std::unique_ptr<QObject>& group, const char* name)
{
    const QQuickItem* const item = part(group, name);
    return item && item->isVisible();
}

}  // namespace

void NTRIPSavedCastersTest::_savesAndUsesTheEnteredCaster()
{
    EnteredCaster entered;
    NTRIPSettings* const settings = entered.settings;
    GPSTest::QmlWindowFixture window(640, 600);
    GPSTest::QmlEngine engine;
    const std::unique_ptr<QObject> group = createGroup(engine, window);
    QVERIFY2(group, qPrintable(engine.lastError()));
    QVERIFY(window.show());

    // Nothing is saved yet, so there is nothing to pick.
    QVERIFY(!shown(group, "ntripSavedCasterPicker"));
    QVERIFY(part(group, "ntripSavedCasterName")->setProperty("text", QStringLiteral(" Field network ")));
    QVERIFY(press(group, "ntripSavedCasterSave"));
    QCOMPARE(settings->savedCasters().size(), 1);
    const NTRIPSavedCaster field = settings->savedCasters().constFirst();
    QCOMPARE(field.name, QStringLiteral("Field network"));
    QCOMPARE(field.host, QStringLiteral("field.example.com"));
    QCOMPARE(field.mountpoint, QStringLiteral("FIELD"));
    QCOMPARE(field.password, QStringLiteral("field-secret"));
    QVERIFY(shown(group, "ntripSavedCasterPreview"));
    const auto preview = part(group, "ntripSavedCasterPreview")->property("text").toString();
    QVERIFY(preview.contains(QStringLiteral("field.example.com:2101")));
    QVERIFY(preview.contains(field.mountpoint));
    QVERIFY(preview.contains(QStringLiteral("No TLS")));
    QVERIFY(!preview.contains(field.username));
    QVERIFY(!preview.contains(field.password));
    QVERIFY(shown(group, "ntripSavedCasterPicker"));
    QCOMPARE(part(group, "ntripSavedCasterPicker")->property("currentText").toString(), field.name);

    // The connection settings stay what is connected to: another caster is entered, and the saved one returns
    // only when it is used.
    settings->ntripServerHostAddress()->setRawValue(QStringLiteral("other.example.com"));
    settings->ntripMountpoint()->setRawValue(QStringLiteral("OTHER"));
    QVERIFY(press(group, "ntripSavedCasterUse"));
    QCOMPARE(entered.host(), field.host);
    QCOMPARE(settings->ntripMountpoint()->rawValue().toString(), field.mountpoint);
    QCOMPARE(settings->ntripPassword()->rawValue().toString(), field.password);

    QVERIFY(press(group, "ntripSavedCasterDelete"));
    QCOMPARE(settings->savedCasters().size(), 1);
    QVERIFY(press(group, "ntripSavedCasterCancel"));
    QVERIFY(!shown(group, "ntripSavedCasterConfirm"));
    QCOMPARE(settings->savedCasters().first(), field);
    QVERIFY(press(group, "ntripSavedCasterDelete"));
    QVERIFY(press(group, "ntripSavedCasterConfirm"));
    QVERIFY(settings->savedCasters().isEmpty());
    QVERIFY(!shown(group, "ntripSavedCasterPicker"));
    // Deleting a saved caster leaves the one that is entered.
    QCOMPARE(entered.host(), field.host);
}

void NTRIPSavedCastersTest::_usingWaitsForADisconnect()
{
    EnteredCaster entered;
    NTRIPSettings* const settings = entered.settings;
    QVERIFY(settings->saveConnectionAsCaster(QStringLiteral("Field network")));
    settings->ntripServerHostAddress()->setRawValue(QStringLiteral("other.example.com"));
    settings->ntripServerConnectEnabled()->setRawValue(true);
    GPSTest::QmlWindowFixture window(640, 600);
    GPSTest::QmlEngine engine;
    const std::unique_ptr<QObject> group = createGroup(engine, window);
    QVERIFY2(group, qPrintable(engine.lastError()));
    QVERIFY(window.show());

    // The page locks the server and mountpoint settings while the connection is on, and a saved caster would write
    // them.
    QVERIFY(shown(group, "ntripSavedCasterUse"));
    QVERIFY(!press(group, "ntripSavedCasterUse"));
    QVERIFY(part(group, "ntripSavedCasterList")->property("note").toString().contains(QStringLiteral("Disconnect")));
    QCOMPARE(entered.host(), QStringLiteral("other.example.com"));

    // Saving and deleting leave the connection as it is.
    QVERIFY(part(group, "ntripSavedCasterName")->setProperty("text", QStringLiteral("Other network")));
    QVERIFY(press(group, "ntripSavedCasterSave"));
    QCOMPARE(settings->savedCasters().size(), 2);
    QVERIFY(settings->ntripServerConnectEnabled()->rawValue().toBool());

    settings->ntripServerConnectEnabled()->setRawValue(false);
    QVERIFY(!part(group, "ntripSavedCasterList")->property("note").toString().contains(QStringLiteral("Disconnect")));
    QVERIFY(part(group, "ntripSavedCasterPicker")->setProperty("currentIndex", 0));
    QVERIFY(press(group, "ntripSavedCasterUse"));
    QCOMPARE(entered.host(), QStringLiteral("field.example.com"));
}

void NTRIPSavedCastersTest::_saveSaysWhenItCannot()
{
    EnteredCaster entered;
    NTRIPSettings* const settings = entered.settings;
    GPSTest::QmlWindowFixture window(640, 600);
    GPSTest::QmlEngine engine;
    const std::unique_ptr<QObject> group = createGroup(engine, window);
    QVERIFY2(group, qPrintable(engine.lastError()));
    QVERIFY(window.show());
    QQuickItem* const name = part(group, "ntripSavedCasterName");
    QVERIFY(name);

    // A caster needs a name and a host to be saved.
    QVERIFY(!press(group, "ntripSavedCasterSave"));
    QVERIFY(name->setProperty("text", QStringLiteral("  ")));
    QVERIFY(!press(group, "ntripSavedCasterSave"));
    QVERIFY(name->setProperty("text", QStringLiteral("One more")));
    settings->ntripServerHostAddress()->setRawValue(QString());
    QVERIFY(!press(group, "ntripSavedCasterSave"));
    settings->ntripServerHostAddress()->setRawValue(QStringLiteral("field.example.com"));

    // A full list takes no other name, which the group says until the list changes.
    for (int i = 0; i < NTRIPSettings::MaxSavedCasters; ++i) {
        QVERIFY(settings->saveConnectionAsCaster(QStringLiteral("Caster %1").arg(i)));
    }
    QVERIFY(!shown(group, "ntripSavedCasterSaveFailed"));
    QVERIFY(press(group, "ntripSavedCasterSave"));
    QCOMPARE(settings->savedCasters().size(), NTRIPSettings::MaxSavedCasters);
    QVERIFY(shown(group, "ntripSavedCasterSaveFailed"));
    QVERIFY(press(group, "ntripSavedCasterDelete"));
    QVERIFY(press(group, "ntripSavedCasterConfirm"));
    QVERIFY(!shown(group, "ntripSavedCasterSaveFailed"));
    QVERIFY(press(group, "ntripSavedCasterSave"));
    QCOMPARE(settings->savedCasters().constLast().name, QStringLiteral("One more"));
}

void NTRIPSavedCastersTest::_confirmReplacement()
{
    EnteredCaster entered;
    auto* settings = entered.settings;
    QVERIFY(settings->saveConnectionAsCaster(QStringLiteral("North")));
    settings->ntripPassword()->setRawValue(QStringLiteral("updated"));
    GPSTest::QmlWindowFixture window(640, 800);
    GPSTest::QmlEngine engine;
    const auto group = createGroup(engine, window);
    QVERIFY2(group, qPrintable(engine.lastError()));
    QVERIFY(window.show());
    auto* name = part(group, "ntripSavedCasterName");
    QVERIFY(name && name->setProperty("text", QStringLiteral(" North ")));
    QVERIFY(press(group, "ntripSavedCasterSave"));
    QCOMPARE(settings->savedCasters().first().password, QStringLiteral("field-secret"));
    QVERIFY(press(group, "ntripSavedCasterCancel"));
    QVERIFY(!press(group, "ntripSavedCasterConfirm"));
    QVERIFY(press(group, "ntripSavedCasterSave"));
    QVERIFY(name->setProperty("text", QStringLiteral("North")));
    QVERIFY(!press(group, "ntripSavedCasterConfirm"));
    QVERIFY(press(group, "ntripSavedCasterSave"));
    QCOMPARE(settings->savedCasters().first().password, QStringLiteral("field-secret"));
    QVERIFY(press(group, "ntripSavedCasterConfirm"));
    QCOMPARE(settings->savedCasters().size(), 1);
    QCOMPARE(settings->savedCasters().first().password, QStringLiteral("updated"));
    QVERIFY(!shown(group, "ntripSavedCasterConfirm"));
}

void NTRIPSavedCastersTest::_priorityAndEligibility()
{
    EnteredCaster entered;
    auto* settings = entered.settings;
    settings->ntripFailoverEnabled()->setRawValue(true);
    QVERIFY(settings->saveConnectionAsCaster(QStringLiteral("Primary")));
    NTRIPManager manager;
    GPSSettingsBindings::bindNtrip(settings, &manager);
    GPSTest::QmlWindowFixture window(640, 800);
    GPSTest::QmlEngine engine;
    const auto group = createGroup(engine, window);
    QVERIFY2(group, qPrintable(engine.lastError()));
    QVERIFY(group->setProperty("ntripManager", QVariant::fromValue(&manager)));
    QVERIFY(window.show());
    auto* picker = part(group, "ntripSavedCasterPicker");
    auto* issue = part(group, "ntripSavedCasterIssue");
    QVERIFY(issue && picker);
    QVERIFY(shown(group, "ntripNoBackup"));
    QVERIFY(issue->isVisible());
    QVERIFY(issue->property("text").toString().contains(QStringLiteral("primary")));
    QVERIFY(!shown(group, "ntripSavedCasterDown"));

    auto backup = settings->savedCasters().first();
    backup.name = QStringLiteral("Backup");
    backup.host = QStringLiteral("backup.example.com");
    backup.mountpoint.clear();
    QVERIFY(settings->saveCaster(backup));
    QVERIFY(picker->setProperty("currentIndex", 1));
    QVERIFY(issue->property("text").toString().contains(QStringLiteral("mountpoint")));
    backup.mountpoint = QStringLiteral("BACKUP");
    backup.useTls = true;
    backup.allowSelfSignedCerts = true;
    QVERIFY(settings->saveCaster(backup));
    QVERIFY(picker->setProperty("currentIndex", 1));
    QVERIFY(issue->property("text").toString().contains(QStringLiteral("certificate")));
    QVERIFY(!issue->property("text").toString().contains(backup.password));
    backup.pinnedCertificate = QStringLiteral("backup.example.com:2101|") + QString(64, u'a');
    QVERIFY(settings->saveCaster(backup));
    QVERIFY(picker->setProperty("currentIndex", 1));
    QVERIFY(!issue->isVisible());
    QVERIFY(!shown(group, "ntripNoBackup"));

    QVERIFY(!press(group, "ntripSavedCasterDown"));
    QVERIFY(press(group, "ntripSavedCasterUp"));
    QCOMPARE(picker->property("currentText").toString(), backup.name);
    QCOMPARE(manager.configuration().savedCasters.first().name, backup.name);
    QVERIFY(!press(group, "ntripSavedCasterUp"));
    QVERIFY(press(group, "ntripSavedCasterDown"));
    QCOMPARE(picker->property("currentText").toString(), backup.name);
    QCOMPARE(settings->savedCasters().last(), backup);
    QVERIFY(press(group, "ntripSavedCasterDelete"));
    QVERIFY(picker->setProperty("currentIndex", 0));
    QVERIFY(!press(group, "ntripSavedCasterConfirm"));
    QCOMPARE(settings->savedCasters().size(), 2);
    QVERIFY(issue->isVisible());
    settings->ntripFailoverEnabled()->setRawValue(false);
    QVERIFY(!issue->isVisible());
}

void NTRIPSavedCastersTest::_invalidPinShowsUseFailure()
{
    EnteredCaster entered;
    auto* settings = entered.settings;
    settings->ntripSavedCasters()->setRawValue(
        QStringLiteral(R"([{"name":"North","host":"fe80::1%2","port":443,"useTls":true,"allowSelfSignedCerts":true,"pinnedCertificate":"[fe80::1%2]:443|bad"}])"));
    QVERIFY(settings->saveConnectionAsCaster(QStringLiteral("Field")));
    GPSTest::QmlWindowFixture window(640, 800);
    GPSTest::QmlEngine engine;
    const auto group = createGroup(engine, window);
    QVERIFY2(group, qPrintable(engine.lastError()));
    QVERIFY(window.show());
    const auto preview = part(group, "ntripSavedCasterPreview")->property("text").toString();
    QVERIFY(preview.contains(QStringLiteral("[fe80::1%2]:443")));
    QVERIFY(preview.contains(QStringLiteral("No mountpoint")));
    QVERIFY(preview.endsWith(QStringLiteral("TLS")));
    QVERIFY(!preview.contains(QStringLiteral("bad")));
    QVERIFY(press(group, "ntripSavedCasterUse"));
    QVERIFY(shown(group, "ntripSavedCasterUseFailed"));
    QCOMPARE(entered.host(), QStringLiteral("field.example.com"));
    QVERIFY(part(group, "ntripSavedCasterPicker")->setProperty("currentIndex", 1));
    QVERIFY(!shown(group, "ntripSavedCasterUseFailed"));
    QVERIFY(press(group, "ntripSavedCasterUse"));
    QVERIFY(!shown(group, "ntripSavedCasterUseFailed"));
}

void NTRIPSavedCastersTest::_activeBackupFollowsConnection()
{
    EnteredCaster entered;
    auto* settings = entered.settings;
    QVERIFY(settings->saveConnectionAsCaster(QStringLiteral("Primary")));
    auto backup = settings->savedCasters().first();
    backup.name = QStringLiteral("Backup");
    backup.host = GPSTest::kBackupHost;
    QVERIFY(settings->saveCaster(backup));
    settings->ntripFailoverEnabled()->setRawValue(true);
    settings->ntripServerConnectEnabled()->setRawValue(true);
    ManualScheduler scheduler;
    NTRIPManager manager(nullptr, &scheduler);
    GPSTest::NTRIPAttempts attempts(manager);
    GPSSettingsBindings::bindNtrip(settings, &manager);
    manager.init();
    GPSTest::QmlWindowFixture window(640, 800);
    GPSTest::QmlEngine engine;
    const auto group = createGroup(engine, window);
    QVERIFY2(group, qPrintable(engine.lastError()));
    QVERIFY(group->setProperty("ntripManager", QVariant::fromValue(&manager)));
    QVERIFY(window.show());
    QVERIFY(_failAttempts(manager, scheduler, attempts, 3));
    QVERIFY(!shown(group, "ntripActiveBackup"));
    attempts.latest->simulateConnect();
    QVERIFY(shown(group, "ntripActiveBackup"));
    QVERIFY(part(group, "ntripActiveBackup")->property("text").toString().contains(backup.name));
    QCOMPARE(part(group, "ntripSavedCasterPicker")->property("currentText").toString(), QStringLiteral("Primary"));
    QVERIFY(settings->moveSavedCaster(backup.name, 0));
    QVERIFY(shown(group, "ntripActiveBackup"));
    QVERIFY(settings->removeSavedCaster(backup.name));
    QVERIFY(!shown(group, "ntripActiveBackup"));
}

void NTRIPSavedCastersTest::_failoverSwitchSetsTheSetting()
{
    EnteredCaster entered;
    Fact* const failover = entered.settings->ntripFailoverEnabled();
    // The connection may be on: the manager takes a change of failover as it comes.
    entered.settings->ntripServerConnectEnabled()->setRawValue(true);
    GPSTest::QmlWindowFixture window(640, 600);
    GPSTest::QmlEngine engine;
    const std::unique_ptr<QObject> group = createGroup(engine, window);
    QVERIFY2(group, qPrintable(engine.lastError()));
    QVERIFY(window.show());
    QVERIFY(shown(group, "ntripFailoverSwitch"));
    QVERIFY(!part(group, "ntripFailoverSwitch")->property("checked").toBool());
    QVERIFY(press(group, "ntripFailoverSwitch"));
    QVERIFY(failover->rawValue().toBool());
    // The switch follows the setting, however that changes.
    failover->setRawValue(false);
    QVERIFY(!part(group, "ntripFailoverSwitch")->property("checked").toBool());
}

UT_REGISTER_TEST(NTRIPSavedCastersTest, TestLabel::Unit)
