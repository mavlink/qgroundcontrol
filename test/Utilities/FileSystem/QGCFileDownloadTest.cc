#include "QGCFileDownloadTest.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>
#include <QtTest/QSignalSpy>

#include "LocalHttpTestServer.h"
#include "QGCCompression.h"
#include "QGCFileDownload.h"
#include "QGCFileHelper.h"

namespace {

enum class FailedDownloadCause
{
    SourceUnreadable,
    HttpNotFound,
    HashMismatch,
    Cancelled,
    CommitFails,
};

}  // namespace

void QGCFileDownloadTest::_testFileDownload()
{
    QGCFileDownload downloader(this);
    QSignalSpy finishedSpy(&downloader, &QGCFileDownload::finished);

    QVERIFY(downloader.start(":/unittest/arducopter.apj"));
    QVERIFY_SIGNAL_WAIT(finishedSpy, TestTimeout::shortMs());
    QCOMPARE(finishedSpy.count(), 1);

    const QList<QVariant> args = finishedSpy.first();
    QVERIFY(args.at(0).toBool());
    const QString localPath = args.at(1).toString();
    QVERIFY(!localPath.isEmpty());
    QVERIFY(QFile::exists(localPath));
    QVERIFY(args.at(2).toString().isEmpty());

    QFile::remove(localPath);
}

void QGCFileDownloadTest::_testFileDownloadRefusedUrl_data()
{
    QTest::addColumn<QString>("url");
    QTest::addColumn<QString>("expectedWarning");

    QTest::newRow("empty") << "" << "Empty URL provided";
    // With an HTTP scheme a string is never a local path, also when it is not a URL that can be fetched
    QTest::newRow("malformed host") << "http://bad host/../../etc/hosts" << "Invalid URL:";
    QTest::newRow("malformed port") << "HTTPS://host:99999/file.bin" << "Invalid URL:";
    QTest::newRow("no host") << "http:/etc/hosts" << "Invalid URL:";
    QTest::newRow("credentials are not reported") << "https://user:secret@host:99999/file.bin" << "Invalid URL:(?!.*secret)";
}

void QGCFileDownloadTest::_testFileDownloadRefusedUrl()
{
    QFETCH(QString, url);
    QFETCH(QString, expectedWarning);

    QGCFileDownload downloader(this);
    QSignalSpy finishedSpy(&downloader, &QGCFileDownload::finished);

    expectLogMessage("Utilities.QGCFileDownload", QtWarningMsg, QRegularExpression(expectedWarning));
    QVERIFY(!downloader.start(url));
    verifyExpectedLogMessage();
    QCOMPARE(finishedSpy.count(), 0);
    QVERIFY(!downloader.errorString().isEmpty());
    QVERIFY2(!downloader.errorString().contains(QStringLiteral("secret")), qPrintable(downloader.errorString()));
}

void QGCFileDownloadTest::_testFileDownloadConcurrentStartRejected()
{
    QGCFileDownload downloader(this);
    QSignalSpy finishedSpy(&downloader, &QGCFileDownload::finished);

    QVERIFY(downloader.start(":/unittest/manifest.json.gz"));
    QVERIFY(downloader.isRunning());
    expectLogMessage("Utilities.QGCFileDownload", QtWarningMsg, QRegularExpression("Download already in progress"));
    QVERIFY(!downloader.start(":/unittest/arducopter.apj"));
    verifyExpectedLogMessage();

    QVERIFY_SIGNAL_WAIT(finishedSpy, TestTimeout::mediumMs());
    QCOMPARE(finishedSpy.count(), 1);
    QVERIFY(finishedSpy.first().at(0).toBool());
}

void QGCFileDownloadTest::_testFileDownloadHashVerificationSuccess()
{
    QGCFileDownload downloader(this);
    QSignalSpy finishedSpy(&downloader, &QGCFileDownload::finished);

    const QString expectedHash = QGCFileHelper::computeFileHash(":/unittest/arducopter.apj");
    QVERIFY(!expectedHash.isEmpty());
    downloader.setExpectedHash(expectedHash);

    QVERIFY(downloader.start(":/unittest/arducopter.apj"));
    QVERIFY_SIGNAL_WAIT(finishedSpy, TestTimeout::mediumMs());
    QCOMPARE(finishedSpy.count(), 1);

    const QList<QVariant> args = finishedSpy.first();
    QVERIFY(args.at(0).toBool());
    const QString localPath = args.at(1).toString();
    QVERIFY(!localPath.isEmpty());
    QVERIFY(QFile::exists(localPath));
    QVERIFY(args.at(2).toString().isEmpty());
    QVERIFY(downloader.errorString().isEmpty());

    QFile::remove(localPath);
}

void QGCFileDownloadTest::_testFileDownloadCustomOutputPath()
{
    QTemporaryDir tempDir;
    QGCFileDownload downloader(this);
    QSignalSpy finishedSpy(&downloader, &QGCFileDownload::finished);

    const QString customOutput = tempDir.filePath(QStringLiteral("qgc_custom_download.apj"));
    QFile::remove(customOutput);
    downloader.setOutputPath(customOutput);

    QVERIFY(downloader.start(":/unittest/arducopter.apj"));
    QVERIFY_SIGNAL_WAIT(finishedSpy, TestTimeout::mediumMs());
    QCOMPARE(finishedSpy.count(), 1);

    const QList<QVariant> args = finishedSpy.first();
    QVERIFY(args.at(0).toBool());
    QCOMPARE(args.at(1).toString(), customOutput);
    QVERIFY(QFile::exists(customOutput));

    QFile::remove(customOutput);
}

void QGCFileDownloadTest::_testFileDownloadOutputPathIsDirectory()
{
    QTemporaryDir tempDir;
    QGCFileDownload downloader(this);
    QSignalSpy finishedSpy(&downloader, &QGCFileDownload::finished);

    downloader.setOutputPath(tempDir.path());
    QVERIFY(!downloader.start(":/unittest/arducopter.apj"));
    QCOMPARE(finishedSpy.count(), 0);
    QVERIFY(!downloader.errorString().isEmpty());
}

void QGCFileDownloadTest::_testFileDownloadCancelSingleCompletion()
{
    QGCFileDownload downloader(this);
    QSignalSpy finishedSpy(&downloader, &QGCFileDownload::finished);

    downloader.setAutoDecompress(true);
    QVERIFY(downloader.start(":/unittest/manifest.json.gz"));
    downloader.cancel();

    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, TestTimeout::mediumMs());
    QVERIFY(!downloader.isRunning());

    const QList<QVariant> args = finishedSpy.first();
    QVERIFY(!args.at(0).toBool());
}

void QGCFileDownloadTest::_outputFileNameIsASingleSegment_data()
{
    QTest::addColumn<QString>("remoteUrl");
    QTest::addColumn<QString>("expected");

    const QString fallback = QStringLiteral("DownloadedFile");
    QTest::newRow("plain name") << "https://host/dir/file.json" << "file.json";
    QTest::newRow("query") << "https://host/dir/file.json?version=1" << "file.json";
    QTest::newRow("encoded query") << "https://host/dir/file.json%3Fversion=1" << "file.json";
    QTest::newRow("local path") << "/dir/file.bin" << "file.bin";
    QTest::newRow("no name") << "https://host/dir/" << fallback;
    // QUrl::fileName() decodes the last segment, so these reach the name as literal separators (mavlink/qgroundcontrol#15084)
    QTest::newRow("encoded backslashes") << "http://host/dir/..%5C..%5CStartup%5Cx.bat" << "x.bat";
    QTest::newRow("encoded drive") << "http://host/dir/C:%5CWindows%5Cx.bat" << "x.bat";
    QTest::newRow("encoded slashes") << "http://host/dir/..%2F..%2Fx.bin" << "x.bin";
    QTest::newRow("encoded separator last") << "http://host/dir/x%5C" << fallback;
    QTest::newRow("drive specifier") << "http://host/dir/C:x.bat" << fallback;
    QTest::newRow("parent directory") << "http://host/dir/.." << fallback;
    QTest::newRow("encoded parent directory") << "http://host/dir/%2E%2E" << fallback;
    QTest::newRow("current directory") << "http://host/dir/." << fallback;
}

void QGCFileDownloadTest::_outputFileNameIsASingleSegment()
{
    QFETCH(QString, remoteUrl);
    QFETCH(QString, expected);

    QCOMPARE(QGCFileDownload::outputFileName(remoteUrl), expected);
}

void QGCFileDownloadTest::_failedDownloadLeavesDestinationUntouched_data()
{
    QTest::addColumn<int>("cause");

    QTest::newRow("source cannot be read") << static_cast<int>(FailedDownloadCause::SourceUnreadable);
    QTest::newRow("HTTP 404") << static_cast<int>(FailedDownloadCause::HttpNotFound);
    QTest::newRow("hash mismatch") << static_cast<int>(FailedDownloadCause::HashMismatch);
    QTest::newRow("cancelled") << static_cast<int>(FailedDownloadCause::Cancelled);
    QTest::newRow("staged file cannot replace the destination") << static_cast<int>(FailedDownloadCause::CommitFails);
}

// A download that fails reports why, and what was at its destination is replaced only by one that succeeds
void QGCFileDownloadTest::_failedDownloadLeavesDestinationUntouched()
{
    QFETCH(int, cause);
    const FailedDownloadCause failure = static_cast<FailedDownloadCause>(cause);

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString destinationName = QStringLiteral("existing.bin");
    const QString destination = tempDir.filePath(destinationName);
    const QByteArray existingContents("existing contents");
    // What a download must leave alone is the file at its destination. For a commit to fail, it is instead a file in
    // a directory that takes the destination's place while the download runs: the staged file cannot replace that.
    const bool commitFails = (failure == FailedDownloadCause::CommitFails);
    const QString existingPath = commitFails ? QDir(destination).filePath(QStringLiteral("occupant.bin")) : destination;
    const auto writeExisting = [&existingPath, &existingContents]() {
        QFile existing(existingPath);
        return existing.open(QIODevice::WriteOnly) && (existing.write(existingContents) == existingContents.size());
    };
    if (!commitFails) {
        QVERIFY(writeExisting());
    }

    QGCFileDownload downloader(this);
    QSignalSpy finishedSpy(&downloader, &QGCFileDownload::finished);
    downloader.setOutputPath(destination);

    TestFixtures::LocalHttpTestServer server;
    const bool replyFails = (failure == FailedDownloadCause::SourceUnreadable) || (failure == FailedDownloadCause::HttpNotFound);
    const bool warns = replyFails || commitFails;
    if (warns) {
        const QString expectedWarning = commitFails ? QStringLiteral("Failed to write downloaded file \\(commit\\)") : QStringLiteral("Download error:");
        expectLogMessage("Utilities.QGCFileDownload", QtWarningMsg, QRegularExpression(expectedWarning));
    }
    switch (failure) {
    case FailedDownloadCause::SourceUnreadable:
        QVERIFY(downloader.start(tempDir.filePath(QStringLiteral("does_not_exist.bin"))));
        break;
    case FailedDownloadCause::HttpNotFound:
        QVERIFY2(server.listen(), "Could not start local test HTTP server");
        server.installHttpResponder("not found", 404);
        QVERIFY(downloader.start(server.url(QStringLiteral("/missing.bin"))));
        break;
    case FailedDownloadCause::HashMismatch:
        downloader.setExpectedHash(QString(64, QLatin1Char('0')));
        QVERIFY(downloader.start(":/unittest/arducopter.apj"));
        break;
    case FailedDownloadCause::Cancelled:
        QVERIFY(downloader.start(":/unittest/arducopter.apj"));
        downloader.cancel();
        break;
    case FailedDownloadCause::CommitFails:
        QVERIFY(downloader.start(":/unittest/arducopter.apj"));
        QVERIFY(QDir().mkpath(destination));
        QVERIFY(writeExisting());
        break;
    }
    QTRY_COMPARE_WITH_TIMEOUT(finishedSpy.count(), 1, TestTimeout::mediumMs());
    if (warns) {
        verifyExpectedLogMessage();
    }
    const QList<QVariant> args = finishedSpy.first();
    QVERIFY(!args.at(0).toBool());             // success
    QVERIFY(args.at(1).toString().isEmpty());  // localPath
    QVERIFY(!args.at(2).toString().isEmpty());
    QVERIFY(!downloader.errorString().isEmpty());
    if (failure == FailedDownloadCause::HashMismatch) {
        QVERIFY(args.at(2).toString().contains(QStringLiteral("Hash verification failed")));
    }

    QFile existing(existingPath);
    QVERIFY(existing.open(QIODevice::ReadOnly));
    QCOMPARE(existing.readAll(), existingContents);
    // Nothing of the failed download is left next to it either
    QCOMPARE(QDir(tempDir.path()).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot), QStringList{destinationName});
    QCOMPARE(QFileInfo(existingPath).dir().entryList(QDir::Files | QDir::Hidden), QStringList{QFileInfo(existingPath).fileName()});
}

// Schemes are case-insensitive: an upper-case one is still a network download, not a local file path
void QGCFileDownloadTest::_httpSchemeIsCaseInsensitive()
{
    const QByteArray payload("upper-case scheme");
    TestFixtures::LocalHttpTestServer server;
    QVERIFY2(server.listen(), "Could not start local test HTTP server");
    server.installHttpResponder(payload);
    QString url = server.url(QStringLiteral("/upper-case-scheme.bin"));
    QVERIFY(url.startsWith(QLatin1String("http:")));
    url.replace(0, 4, QStringLiteral("HTTP"));

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    QGCFileDownload downloader(this);
    QSignalSpy finishedSpy(&downloader, &QGCFileDownload::finished);
    downloader.setOutputPath(tempDir.filePath(QStringLiteral("downloaded.bin")));

    QVERIFY(downloader.start(url));
    QVERIFY_SIGNAL_WAIT(finishedSpy, TestTimeout::mediumMs());
    QVERIFY2(finishedSpy.first().at(0).toBool(), qPrintable(finishedSpy.first().at(2).toString()));

    QFile downloaded(downloader.localPath());
    QVERIFY(downloaded.open(QIODevice::ReadOnly));
    QCOMPARE(downloaded.readAll(), payload);
}

void QGCFileDownloadTest::_testAutoDecompressGzip()
{
    // Test downloading a .gz file with autoDecompress=true
    // Uses manifest.json.gz from compression test resources
    QGCFileDownload* const downloader = new QGCFileDownload(this);
    QString resultLocalFile;
    QString resultErrorMsg;
    (void) connect(downloader, &QGCFileDownload::finished, this, [&resultLocalFile, &resultErrorMsg](bool success, const QString& localFile, const QString& errorMsg) {
        QVERIFY(success);
        resultLocalFile = localFile;
        resultErrorMsg = errorMsg;
    });
    QSignalSpy spy(downloader, &QGCFileDownload::finished);
    // Download with autoDecompress=true
    downloader->setAutoDecompress(true);
    QVERIFY(downloader->start(":/unittest/manifest.json.gz"));
    QVERIFY_SIGNAL_WAIT(spy, TestTimeout::mediumMs());
    downloader->deleteLater();
    // Verify no error
    QVERIFY2(resultErrorMsg.isEmpty(), qPrintable(resultErrorMsg));
    // Verify the output file is decompressed (should be manifest.json, not .gz)
    QVERIFY2(!resultLocalFile.isEmpty(), "Local file path is empty");
    QVERIFY2(!resultLocalFile.endsWith(".gz"), "File should be decompressed (no .gz extension)");
    QVERIFY2(QFile::exists(resultLocalFile), qPrintable("Output file doesn't exist: " + resultLocalFile));
    // Verify content is valid JSON (not compressed data)
    QFile outputFile(resultLocalFile);
    QVERIFY(outputFile.open(QIODevice::ReadOnly));
    const QByteArray content = outputFile.readAll();
    outputFile.close();
    QVERIFY2(!content.isEmpty(), "Decompressed file is empty");
    QVERIFY2(content.contains("\"name\""), "Content doesn't look like valid JSON");
    // Cleanup
    QFile::remove(resultLocalFile);
}

void QGCFileDownloadTest::_testAutoDecompressDisabled()
{
    // Test downloading a .gz file with autoDecompress=false (default)
    // The file should remain compressed
    QGCFileDownload* const downloader = new QGCFileDownload(this);
    QString resultLocalFile;
    QString resultErrorMsg;
    (void) connect(downloader, &QGCFileDownload::finished, this, [&resultLocalFile, &resultErrorMsg](bool success, const QString& localFile, const QString& errorMsg) {
        QVERIFY(success);
        resultLocalFile = localFile;
        resultErrorMsg = errorMsg;
    });
    QSignalSpy spy(downloader, &QGCFileDownload::finished);
    // Download with autoDecompress=false (default)
    downloader->setAutoDecompress(false);
    QVERIFY(downloader->start(":/unittest/manifest.json.gz"));
    QVERIFY_SIGNAL_WAIT(spy, TestTimeout::mediumMs());
    downloader->deleteLater();
    // Verify no error
    QVERIFY2(resultErrorMsg.isEmpty(), qPrintable(resultErrorMsg));
    // Verify the output file is still compressed (.gz extension)
    QVERIFY2(!resultLocalFile.isEmpty(), "Local file path is empty");
    QVERIFY2(resultLocalFile.endsWith(".gz"), "File should remain compressed with .gz extension");
    QVERIFY2(QFile::exists(resultLocalFile), qPrintable("Output file doesn't exist: " + resultLocalFile));
    // Verify content is compressed (starts with gzip magic bytes 1f 8b)
    QFile outputFile(resultLocalFile);
    QVERIFY(outputFile.open(QIODevice::ReadOnly));
    const QByteArray content = outputFile.readAll();
    outputFile.close();
    QVERIFY2(!content.isEmpty(), "File is empty");
    QVERIFY2(content.size() >= 2, "File too small to be gzip");
    QVERIFY2(static_cast<unsigned char>(content[0]) == 0x1f && static_cast<unsigned char>(content[1]) == 0x8b, "File doesn't have gzip magic bytes");
    // Cleanup
    QFile::remove(resultLocalFile);
}

void QGCFileDownloadTest::_testAutoDecompressUncompressedFile()
{
    // Test downloading a non-compressed file with autoDecompress=true
    // Should work normally without any decompression attempt
    QGCFileDownload* const downloader = new QGCFileDownload(this);
    QString resultLocalFile;
    QString resultErrorMsg;
    (void) connect(downloader, &QGCFileDownload::finished, this, [&resultLocalFile, &resultErrorMsg](bool success, const QString& localFile, const QString& errorMsg) {
        QVERIFY(success);
        resultLocalFile = localFile;
        resultErrorMsg = errorMsg;
    });
    QSignalSpy spy(downloader, &QGCFileDownload::finished);
    // Download non-compressed file with autoDecompress=true
    downloader->setAutoDecompress(true);
    QVERIFY(downloader->start(":/unittest/arducopter.apj"));
    QVERIFY_SIGNAL_WAIT(spy, TestTimeout::mediumMs());
    downloader->deleteLater();
    // Verify no error
    QVERIFY2(resultErrorMsg.isEmpty(), qPrintable(resultErrorMsg));
    // Verify file downloaded successfully
    QVERIFY2(!resultLocalFile.isEmpty(), "Local file path is empty");
    QVERIFY2(QFile::exists(resultLocalFile), qPrintable("Output file doesn't exist: " + resultLocalFile));
    QVERIFY2(QFileInfo(resultLocalFile).size() > 0, "Downloaded file is empty");
    // Cleanup
    QFile::remove(resultLocalFile);
}

// ============================================================================
// Integration Tests (Download + Compression)
// ============================================================================
void QGCFileDownloadTest::_testDownloadAndExtractZip()
{
    QTemporaryDir tempDir;
    // Integration test: Download a ZIP archive and extract it
    // This tests the full workflow of QGCFileDownload + QGCCompression
    QGCFileDownload* const downloader = new QGCFileDownload(this);
    QString resultLocalFile;
    QString resultErrorMsg;
    (void) connect(downloader, &QGCFileDownload::finished, this, [&resultLocalFile, &resultErrorMsg](bool success, const QString& localFile, const QString& errorMsg) {
        QVERIFY(success);
        resultLocalFile = localFile;
        resultErrorMsg = errorMsg;
    });
    QSignalSpy spy(downloader, &QGCFileDownload::finished);
    // Download ZIP archive (no auto-decompress for archives)
    downloader->setAutoDecompress(false);
    QVERIFY(downloader->start(":/unittest/manifest.json.zip"));
    QVERIFY_SIGNAL_WAIT(spy, TestTimeout::mediumMs());
    downloader->deleteLater();
    // Verify download succeeded
    QVERIFY2(resultErrorMsg.isEmpty(), qPrintable(resultErrorMsg));
    QVERIFY2(QFile::exists(resultLocalFile), qPrintable("Downloaded file doesn't exist: " + resultLocalFile));
    // Create temp directory for extraction
    const QString extractDir = tempDir.path() + "/extract_zip";
    QDir().mkpath(extractDir);
    QVERIFY(!extractDir.isEmpty());
    // Extract the downloaded archive using QGCCompression
    const bool extractResult = QGCCompression::extractArchive(resultLocalFile, extractDir);
    QVERIFY2(extractResult, qPrintable("Extraction failed: " + QGCCompression::lastErrorString()));
    // Verify extracted content
    const QString extractedFile = extractDir + "/manifest.json";
    QVERIFY2(QFile::exists(extractedFile), qPrintable("Extracted file doesn't exist: " + extractedFile));
    // Verify extracted content is valid JSON
    QFile jsonFile(extractedFile);
    QVERIFY(jsonFile.open(QIODevice::ReadOnly));
    const QByteArray jsonData = jsonFile.readAll();
    jsonFile.close();
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonData, &parseError);
    QVERIFY2(!doc.isNull(), qPrintable("Invalid JSON: " + parseError.errorString()));
    QVERIFY(doc.isObject());
    QVERIFY(doc.object().contains("name"));
    // Cleanup downloaded file
    QFile::remove(resultLocalFile);
}

void QGCFileDownloadTest::_testDownloadDecompressAndParse()
{
    // Integration test: Download a gzipped JSON file, decompress it, and parse
    // This tests the full workflow with auto-decompression
    QGCFileDownload* const downloader = new QGCFileDownload(this);
    QString resultLocalFile;
    QString resultErrorMsg;
    (void) connect(downloader, &QGCFileDownload::finished, this, [&resultLocalFile, &resultErrorMsg](bool success, const QString& localFile, const QString& errorMsg) {
        QVERIFY(success);
        resultLocalFile = localFile;
        resultErrorMsg = errorMsg;
    });
    QSignalSpy spy(downloader, &QGCFileDownload::finished);
    // Download with auto-decompress enabled
    downloader->setAutoDecompress(true);
    QVERIFY(downloader->start(":/unittest/manifest.json.gz"));
    QVERIFY_SIGNAL_WAIT(spy, TestTimeout::mediumMs());
    downloader->deleteLater();
    // Verify download and decompression succeeded
    QVERIFY2(resultErrorMsg.isEmpty(), qPrintable(resultErrorMsg));
    QVERIFY2(QFile::exists(resultLocalFile), qPrintable("Decompressed file doesn't exist: " + resultLocalFile));
    // Parse the decompressed JSON directly
    QFile jsonFile(resultLocalFile);
    QVERIFY(jsonFile.open(QIODevice::ReadOnly));
    const QByteArray jsonData = jsonFile.readAll();
    jsonFile.close();
    // Verify it's valid JSON
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonData, &parseError);
    QVERIFY2(!doc.isNull(), qPrintable("Invalid JSON after decompression: " + parseError.errorString()));
    QVERIFY(doc.isObject());
    // Verify expected content
    const QJsonObject obj = doc.object();
    QVERIFY(obj.contains("name"));
    QCOMPARE(obj.value("name").toString(), QStringLiteral("test"));
    // Cleanup
    QFile::remove(resultLocalFile);
}

UT_REGISTER_TEST(QGCFileDownloadTest, TestLabel::Integration, TestLabel::Utilities)
