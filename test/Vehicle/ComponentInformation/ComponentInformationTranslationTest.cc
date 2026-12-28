#include "ComponentInformationTranslationTest.h"

#include <QtCore/QTextStream>
#include <QtTest/QSignalSpy>

#include "ComponentInformationTranslation.h"
#include "FileFixtures.h"
#include "LocalHttpTestServer.h"
#include "QGCCachedFileDownload.h"
#include "UnitTest.h"

void ComponentInformationTranslationTest::_basic_test()
{
    QString translationJson = ":/unittest/TranslationTest.json";
    const QByteArray translationTs = TestFixtures::readFile(QStringLiteral(":/unittest/TranslationTest_de_DE.ts"));
    ComponentInformationTranslation* translation = new ComponentInformationTranslation(this, new QGCCachedFileDownload("", this));
    QString tempFilename = translation->translateJsonUsingTS(translationJson, translationTs);
    QVERIFY(!tempFilename.isEmpty());
    // Another vehicle can translate the same metadata before this file is read
    const QString otherFilename = translation->translateJsonUsingTS(translationJson, translationTs);
    QVERIFY(otherFilename != tempFilename);
    QVERIFY(QFile::remove(otherFilename));
    // Compare json files
    QFile translationJsonFile(translationJson);
    QVERIFY(translationJsonFile.open(QFile::ReadOnly | QFile::Text));
    QByteArray expectedOutput = translationJsonFile.readAll().replace("translate-me", "TRANSLATED");
    QJsonDocument expectedJson;
    readJson(expectedOutput, expectedJson);
    QFile tempJson(tempFilename);
    QVERIFY(tempJson.open(QFile::ReadOnly | QFile::Text));
    QByteArray translatedOutput = tempJson.readAll();
    QVERIFY(tempJson.remove());
    QJsonDocument translatedJson;
    readJson(translatedOutput, translatedJson);
    QVERIFY(expectedJson == translatedJson);
}

void ComponentInformationTranslationTest::readJson(const QByteArray& bytes, QJsonDocument& jsonDoc)
{
    QJsonParseError parseError;
    jsonDoc = QJsonDocument::fromJson(bytes, &parseError);
    QVERIFY2(parseError.error == QJsonParseError::NoError, qPrintable(parseError.errorString()));
    QVERIFY(!jsonDoc.isEmpty());
}

void ComponentInformationTranslationTest::_downloadAndTranslateFromSummary_test()
{
    const QString summaryPath = tempFilePath(QStringLiteral("summary.json"));
    const QString locale = QLocale::system().name();

    // Skip test on English locales since translation is intentionally skipped
    if (locale.startsWith(QLatin1String("en"))) {
        QSKIP("Translation is skipped for English locales");
    }

    QFile translationTs(QStringLiteral(":/unittest/TranslationTest_de_DE.ts"));
    QVERIFY(translationTs.open(QIODevice::ReadOnly));
    TestFixtures::LocalHttpTestServer server;
    QVERIFY2(server.listen(), "Could not start local test HTTP server");
    server.installHttpResponder(translationTs.readAll());

    QFile summaryFile(summaryPath);
    QVERIFY(summaryFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
    QTextStream summaryStream(&summaryFile);
    summaryStream << "{\n";
    summaryStream << "  \"" << locale << "\": {\n";
    summaryStream << "    \"url\": \"" << server.url(QStringLiteral("/TranslationTest_de_DE.ts")) << "\"\n";
    summaryStream << "  }\n";
    summaryStream << "}\n";
    summaryFile.close();

    QGCCachedFileDownload cachedDownloader(tempDirPath(), this);
    ComponentInformationTranslation translation(this, &cachedDownloader);

    QSignalSpy completeSpy(&translation, &ComponentInformationTranslation::downloadComplete);

    QVERIFY(translation.downloadAndTranslate(summaryPath, QStringLiteral(":/unittest/TranslationTest.json"), 3600, QStringLiteral("TEST")));
    QVERIFY_SIGNAL_WAIT(completeSpy, TestTimeout::mediumMs());
    QCOMPARE(completeSpy.count(), 1);

    const QList<QVariant> args = completeSpy.first();
    const QString translatedPath = args.at(0).toString();
    const QString error = args.at(1).toString();
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(!translatedPath.isEmpty());
    QVERIFY(QFile::exists(translatedPath));

    QFile translatedFile(translatedPath);
    QVERIFY(translatedFile.open(QIODevice::ReadOnly | QIODevice::Text));
    const QByteArray translatedData = translatedFile.readAll();
    QVERIFY(translatedFile.remove());
    QVERIFY(translatedData.contains("TRANSLATED"));
}

void ComponentInformationTranslationTest::_downloadAndTranslateMissingLocale_test()
{
    // The warning is only emitted on non-English locales; English locales return early
    // before the summary is parsed, so this is environment-dependent noise.
    ignoreLogMessage("ComponentInformation.ComponentInformationTranslation", QtWarningMsg, QRegularExpression(QStringLiteral("not found in translation json")));

    const QString summaryPath = tempFilePath(QStringLiteral("summary_missing_locale.json"));
    QFile summaryFile(summaryPath);
    QVERIFY(summaryFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
    QTextStream summaryStream(&summaryFile);
    summaryStream << "{\n";
    summaryStream << "  \"zz_ZZ\": {\n";
    summaryStream << "    \"url\": \":/unittest/TranslationTest_de_DE.ts\"\n";
    summaryStream << "  }\n";
    summaryStream << "}\n";
    summaryFile.close();

    QGCCachedFileDownload cachedDownloader(tempDirPath(), this);
    ComponentInformationTranslation translation(this, &cachedDownloader);

    QSignalSpy completeSpy(&translation, &ComponentInformationTranslation::downloadComplete);
    QVERIFY(!translation.downloadAndTranslate(summaryPath, QStringLiteral(":/unittest/TranslationTest.json"), 3600, QStringLiteral("TEST")));
    QCOMPARE(completeSpy.count(), 0);
}

void ComponentInformationTranslationTest::_downloadAndTranslateMissingUrl_test()
{
    // The warning is only emitted on non-English locales; English locales return early
    // before the summary is parsed, so this is environment-dependent noise.
    ignoreLogMessage("ComponentInformation.ComponentInformationTranslation", QtWarningMsg, QRegularExpression(QStringLiteral("has no url in translation json")));

    const QString summaryPath = tempFilePath(QStringLiteral("summary_missing_url.json"));
    const QString locale = QLocale::system().name();

    QFile summaryFile(summaryPath);
    QVERIFY(summaryFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
    QTextStream summaryStream(&summaryFile);
    summaryStream << "{\n";
    summaryStream << "  \"" << locale << "\": {\n";
    summaryStream << "    \"unused\": \"value\"\n";
    summaryStream << "  }\n";
    summaryStream << "}\n";
    summaryFile.close();

    QGCCachedFileDownload cachedDownloader(tempDirPath(), this);
    ComponentInformationTranslation translation(this, &cachedDownloader);

    QSignalSpy completeSpy(&translation, &ComponentInformationTranslation::downloadComplete);
    QVERIFY(!translation.downloadAndTranslate(summaryPath, QStringLiteral(":/unittest/TranslationTest.json"), 3600, QStringLiteral("TEST")));
    QCOMPARE(completeSpy.count(), 0);
}

void ComponentInformationTranslationTest::_downloadAndTranslateInvalidSummaryJson_test()
{
    // The warning is only emitted on non-English locales; English locales return early
    // before the summary is parsed, so this is environment-dependent noise.
    ignoreLogMessage("ComponentInformation.ComponentInformationTranslation", QtWarningMsg, QRegularExpression(QStringLiteral("summary json file open failed")));

    const QString summaryPath = tempFilePath(QStringLiteral("summary_invalid.json"));
    QFile summaryFile(summaryPath);
    QVERIFY(summaryFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text));
    summaryFile.write("{ invalid json");
    summaryFile.close();

    QGCCachedFileDownload cachedDownloader(tempDirPath(), this);
    ComponentInformationTranslation translation(this, &cachedDownloader);

    QSignalSpy completeSpy(&translation, &ComponentInformationTranslation::downloadComplete);
    QVERIFY(!translation.downloadAndTranslate(summaryPath, QStringLiteral(":/unittest/TranslationTest.json"), 3600, QStringLiteral("TEST")));
    QCOMPARE(completeSpy.count(), 0);
}

void ComponentInformationTranslationTest::_summaryUrlMustBeHttp_data()
{
    QTest::addColumn<QString>("url");
    QTest::addColumn<bool>("accepted");

    QTest::newRow("http") << "http://host/translation.ts" << true;
    QTest::newRow("upper-case https") << "HTTPS://host/translation.ts" << true;
    QTest::newRow("local path") << "/etc/hosts" << false;
    QTest::newRow("file URL") << "file:///etc/hosts" << false;
    QTest::newRow("Qt resource") << ":/unittest/TranslationTest_de_DE.ts" << false;
    QTest::newRow("MAVLink FTP") << "mftp://translation.ts" << false;
    // Not URLs that can be fetched, although they have the scheme
    QTest::newRow("malformed host") << "http://bad host/../../etc/hosts" << false;
    QTest::newRow("malformed port") << "https://host:99999/translation.ts" << false;
    QTest::newRow("no host") << "http:/etc/hosts" << false;
    QTest::newRow("credentials are not reported") << "https://user:secret@host:99999/translation.ts" << false;
}

// The summary comes from the vehicle, and the downloader reads anything that is not an HTTP URL as a local file
void ComponentInformationTranslationTest::_summaryUrlMustBeHttp()
{
    QFETCH(QString, url);
    QFETCH(bool, accepted);

    const QString summaryPath = tempFilePath(QStringLiteral("summary.json"));
    QVERIFY(TestFixtures::writeFile(summaryPath, QJsonDocument(QJsonObject{{QStringLiteral("de_DE"), QJsonObject{{QStringLiteral("url"), url}}}}).toJson()));

    QGCCachedFileDownload cachedDownloader(tempDirPath(), this);
    ComponentInformationTranslation translation(this, &cachedDownloader);

    if (!accepted) {
        expectLogMessage("ComponentInformation.ComponentInformationTranslation", QtWarningMsg, QRegularExpression("is not an HTTP URL(?!.*secret)"));
    }
    QCOMPARE(translation.getUrlFromSummaryJson(summaryPath, QStringLiteral("de_DE"), QStringLiteral("TEST")), accepted ? url : QString());
    if (!accepted) {
        verifyExpectedLogMessage();
    }
}

void ComponentInformationTranslationTest::_onDownloadCompletedFailurePropagatesError_test()
{
    QGCCachedFileDownload cachedDownloader(tempDirPath(), this);
    ComponentInformationTranslation translation(this, &cachedDownloader);
    translation._toTranslateJsonFile = QStringLiteral(":/unittest/TranslationTest.json");

    QSignalSpy completeSpy(&translation, &ComponentInformationTranslation::downloadComplete);

    translation.onDownloadCompleted(false, QString(), QStringLiteral("simulated failure"), false);
    QCOMPARE(completeSpy.count(), 1);

    const QList<QVariant> args = completeSpy.first();
    QVERIFY(args.at(0).toString().isEmpty());
    QCOMPARE(args.at(1).toString(), QStringLiteral("simulated failure"));
}

void ComponentInformationTranslationTest::_downloadedTranslationIsReadAndRemoved_data()
{
    QTest::addColumn<QByteArray>("download");
    QTest::addColumn<QString>("error");

    const QByteArray ts = TestFixtures::readFile(QStringLiteral(":/unittest/TranslationTest_de_DE.ts"));
    const QByteArray compressed = TestFixtures::gzipMember(ts);
    QTest::newRow("plain") << ts << "";
    QTest::newRow("compressed") << compressed << "";
    QTest::newRow("truncated") << compressed.first(compressed.size() / 2) << "Could not read translation file";
    QTest::newRow("missing") << QByteArray() << "Could not read translation file";
}

void ComponentInformationTranslationTest::_downloadedTranslationIsReadAndRemoved()
{
    QFETCH(QByteArray, download);
    QFETCH(QString, error);

    QGCCachedFileDownload cachedDownloader(tempDirPath(), this);
    ComponentInformationTranslation translation(this, &cachedDownloader);
    translation._toTranslateJsonFile = QStringLiteral(":/unittest/TranslationTest.json");
    const QString downloadPath = download.isEmpty() ? tempFilePath(QStringLiteral("translation.ts")) : writeTempFile(QStringLiteral("translation.ts"), download);

    QSignalSpy completeSpy(&translation, &ComponentInformationTranslation::downloadComplete);
    translation.onDownloadCompleted(true, downloadPath, QString(), false);
    QCOMPARE(completeSpy.count(), 1);

    const QString translatedPath = completeSpy.first().at(0).toString();
    const QString errorMsg = completeSpy.first().at(1).toString();
    QVERIFY2(error.isEmpty() ? errorMsg.isEmpty() : errorMsg.startsWith(error), qPrintable(errorMsg));
    QCOMPARE(translatedPath.isEmpty(), !error.isEmpty());
    if (error.isEmpty()) {
        QVERIFY(TestFixtures::readFile(translatedPath).contains("TRANSLATED"));
        QVERIFY(QFile::remove(translatedPath));
    }
    QVERIFY(!QFile::exists(downloadPath));
}

UT_REGISTER_TEST_LIGHTWEIGHT(ComponentInformationTranslationTest)
