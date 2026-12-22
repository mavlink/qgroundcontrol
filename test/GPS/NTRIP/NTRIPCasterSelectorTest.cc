#include "NTRIPCasterSelectorTest.h"

#include "NTRIPCasterSelector.h"
#include "Support/NTRIPTestBase.h"

using namespace GPSTest;

namespace {

/// Fails the caster in use until its attempts are used up.
void exhaustAttempts(NTRIPCasterSelector& selector)
{
    for (int attempt = 1; attempt <= NTRIPCasterSelector::FAILOVER_ATTEMPTS; ++attempt) {
        QVERIFY(!selector.savedCaster());
        (void) selector.recordFailure(selector.connection(), true, {}, 0);
    }
}

}  // namespace

void NTRIPCasterSelectorTest::_onlyUsableCastersTaken_data()
{
    QTest::addColumn<NTRIPCasterSelector::SavedCaster>("caster");
    QTest::addColumn<bool>("used");
    const auto changed = [](auto change) {
        NTRIPCasterSelector::SavedCaster caster = savedCaster(QStringLiteral("Backup"));
        change(caster.connection);
        return caster;
    };
    QTest::newRow("another-host") << changed([](NTRIPConnectionConfig&) {}) << true;
    // The caster that is entered, saved: only its trusted certificate may differ.
    QTest::newRow("the-entered-caster") << changed([](NTRIPConnectionConfig& connection) {
        connection.host = mockCasterConfiguration().connection.host;
        connection.pinnedCertificate = QStringLiteral("caster.example.com:2101|") + QString(64, u'a');
    }) << false;
    QTest::newRow("another-mountpoint-of-the-entered-caster") << changed([](NTRIPConnectionConfig& connection) {
        connection.host = mockCasterConfiguration().connection.host;
        connection.mountpoint = QStringLiteral("OTHER");
    }) << true;
    QTest::newRow("no-mountpoint") << changed([](NTRIPConnectionConfig& connection) { connection.mountpoint.clear(); }) << false;
    // A self-signed certificate is accepted only against the one trusted before.
    QTest::newRow("self-signed-never-trusted") << changed([](NTRIPConnectionConfig& connection) {
        connection.useTls = true;
        connection.allowSelfSignedCerts = true;
    }) << false;
    QTest::newRow("self-signed-other-endpoint") << changed([](NTRIPConnectionConfig& connection) {
        connection.useTls = true;
        connection.allowSelfSignedCerts = true;
        connection.pinnedCertificate = QStringLiteral("example.net:2101|") + QString(64, u'a');
    }) << false;
    QTest::newRow("self-signed-missing-digest") << changed([](NTRIPConnectionConfig& connection) {
        connection.useTls = true;
        connection.allowSelfSignedCerts = true;
        connection.pinnedCertificate = connection.endpoint() + QLatin1Char('|');
    }) << false;
    QTest::newRow("self-signed-non-hex") << changed([](NTRIPConnectionConfig& connection) {
        connection.useTls = true;
        connection.allowSelfSignedCerts = true;
        connection.pinnedCertificate = connection.endpoint() + QLatin1Char('|') + QString(64, u'z');
    }) << false;
    QTest::newRow("self-signed-ipv6") << changed([](NTRIPConnectionConfig& connection) {
        connection.host = QStringLiteral("fe80::1%2");
        connection.useTls = true;
        connection.allowSelfSignedCerts = true;
        connection.pinnedCertificate = QStringLiteral("[fe80::1%2]:2101|") + QString(64, u'a');
    }) << true;
    QTest::newRow("self-signed-trusted") << changed([](NTRIPConnectionConfig& connection) {
        connection.useTls = true;
        connection.allowSelfSignedCerts = true;
        connection.pinnedCertificate = connection.host + QLatin1Char(':') + QString::number(connection.port) + QLatin1Char('|') + QString(64, u'a');
    }) << true;
}

void NTRIPCasterSelectorTest::_onlyUsableCastersTaken()
{
    QFETCH(NTRIPCasterSelector::SavedCaster, caster);
    QFETCH(bool, used);
    const auto entered = mockCasterConfiguration().connection;
    NTRIPCasterSelector selector;
    selector.setCasters(entered, {caster}, true);
    QCOMPARE(selector.issues(0).size(), 1);
    QCOMPARE(selector.issues(0).first().isEmpty(), used);
    exhaustAttempts(selector);
    QCOMPARE(selector.savedCaster().has_value(), used);
    QCOMPARE(selector.connection(), used ? caster.connection : entered);
}

void NTRIPCasterSelectorTest::_equivalentCasterAddresses_data()
{
    QTest::addColumn<QString>("host");
    QTest::addColumn<QString>("alias");
    QTest::addColumn<bool>("equivalent");
    QTest::newRow("ipv6") << QStringLiteral("::1") << QStringLiteral("[::1]") << true;
    QTest::newRow("dns") << QStringLiteral("caster.example.com") << QStringLiteral("CASTER.example.com") << true;
    QTest::newRow("scope") << QStringLiteral("fe80::1%2") << QStringLiteral("[fe80::1%3]") << false;
}

void NTRIPCasterSelectorTest::_equivalentCasterAddresses()
{
    QFETCH(QString, host);
    QFETCH(QString, alias);
    QFETCH(bool, equivalent);
    const auto backup = savedCaster(QStringLiteral("Backup"), alias);
    auto account = backup;
    account.connection.username = QStringLiteral("other");
    auto mount = backup;
    mount.connection.mountpoint = QStringLiteral("OTHER");
    auto tls = backup;
    tls.connection.useTls = true;
    auto entered = mockCasterConfiguration().connection;
    entered.host = host;
    NTRIPCasterSelector selector;
    selector.setCasters(entered, {backup, account, mount, tls}, true);
    const auto issues = selector.issues(0);
    QCOMPARE(issues.size(), 4);
    QCOMPARE(!issues.first().isEmpty(), equivalent);
    for (const auto& issue : issues.sliced(1)) {
        QVERIFY(issue.isEmpty());
    }
    exhaustAttempts(selector);
    QCOMPARE(selector.connection(), equivalent ? account.connection : backup.connection);
}

UT_REGISTER_TEST_LIGHTWEIGHT(NTRIPCasterSelectorTest, TestLabel::Unit)
