#include "QGCArchiveWatcherTest.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtTest/QSignalSpy>

#include "QGCArchiveWatcher.h"
#include "QGCCompression.h"

void QGCArchiveWatcherTest::init()
{
    UnitTest::init();
    _tempDir = QTemporaryDir();
    QVERIFY(_tempDir.isValid());
    _outputDirPath = _tempDir.path() + "/output";
    QVERIFY(QDir().mkpath(_outputDirPath));
}

void QGCArchiveWatcherTest::cleanup()
{
    _outputDirPath.clear();
    UnitTest::cleanup();
}

// ============================================================================
// Helper Methods
// ============================================================================
void QGCArchiveWatcherTest::_createTestArchive(const QString& path)
{
    // Copy test ZIP from resources
    QFile resourceFile(":/unittest/manifest.json.zip");
    QVERIFY(resourceFile.exists());
    QVERIFY(resourceFile.copy(path));
    // Make writable (copy from resource is read-only)
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
}

void QGCArchiveWatcherTest::_createTestCompressedFile(const QString& path)
{
    // Copy test gzipped file from resources
    QFile resourceFile(":/unittest/manifest.json.gz");
    QVERIFY(resourceFile.exists());
    QVERIFY(resourceFile.copy(path));
    QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
}

// ============================================================================
// Configuration tests
// ============================================================================
void QGCArchiveWatcherTest::_testDefaultConfiguration()
{
    QGCArchiveWatcher watcher;
    QCOMPARE(watcher.filterMode(), QGCArchiveWatcher::FilterMode::Both);
    QVERIFY(!watcher.autoDecompress());
    QVERIFY(watcher.outputDirectory().isEmpty());
    QVERIFY(!watcher.removeAfterExtraction());
    QCOMPARE(watcher.debounceDelay(), 500);  // Default for archive watcher
    QVERIFY(!watcher.isExtracting());
    QCOMPARE(watcher.progress(), 0.0);
}

void QGCArchiveWatcherTest::_testSetFilterMode()
{
    QGCArchiveWatcher watcher;
    watcher.setFilterMode(QGCArchiveWatcher::FilterMode::Archives);
    QCOMPARE(watcher.filterMode(), QGCArchiveWatcher::FilterMode::Archives);
    watcher.setFilterMode(QGCArchiveWatcher::FilterMode::Compressed);
    QCOMPARE(watcher.filterMode(), QGCArchiveWatcher::FilterMode::Compressed);
    watcher.setFilterMode(QGCArchiveWatcher::FilterMode::Both);
    QCOMPARE(watcher.filterMode(), QGCArchiveWatcher::FilterMode::Both);
}

void QGCArchiveWatcherTest::_testSetAutoDecompress()
{
    QGCArchiveWatcher watcher;
    QSignalSpy spy(&watcher, &QGCArchiveWatcher::autoDecompressChanged);
    QVERIFY(!watcher.autoDecompress());
    watcher.setAutoDecompress(true);
    QVERIFY(watcher.autoDecompress());
    QCOMPARE(spy.count(), 1);
    // Setting same value shouldn't emit
    watcher.setAutoDecompress(true);
    QCOMPARE(spy.count(), 1);
    watcher.setAutoDecompress(false);
    QVERIFY(!watcher.autoDecompress());
    QCOMPARE(spy.count(), 2);
}

void QGCArchiveWatcherTest::_testSetOutputDirectory()
{
    QGCArchiveWatcher watcher;
    QSignalSpy spy(&watcher, &QGCArchiveWatcher::outputDirectoryChanged);
    QVERIFY(watcher.outputDirectory().isEmpty());
    watcher.setOutputDirectory("/tmp/test");
    QCOMPARE(watcher.outputDirectory(), QString("/tmp/test"));
    QCOMPARE(spy.count(), 1);
    // Setting same value shouldn't emit
    watcher.setOutputDirectory("/tmp/test");
    QCOMPARE(spy.count(), 1);
}

// ============================================================================
// Directory watching tests
// ============================================================================
void QGCArchiveWatcherTest::_testWatchDirectory()
{
    QGCArchiveWatcher watcher;
    QVERIFY(watcher.watchDirectory(_tempDir.path()));
    QCOMPARE(watcher.watchedDirectories().size(), 1);
    QVERIFY(watcher.watchedDirectories().contains(QFileInfo(_tempDir.path()).absoluteFilePath()));
}

void QGCArchiveWatcherTest::_testUnwatchDirectory()
{
    QGCArchiveWatcher watcher;
    QVERIFY(watcher.watchDirectory(_tempDir.path()));
    QCOMPARE(watcher.watchedDirectories().size(), 1);
    QVERIFY(watcher.unwatchDirectory(_tempDir.path()));
    QVERIFY(watcher.watchedDirectories().isEmpty());
}

void QGCArchiveWatcherTest::_testWatchedDirectories()
{
    // Create subdirectories
    const QString dir1 = _tempDir.filePath("watch1");
    const QString dir2 = _tempDir.filePath("watch2");
    QVERIFY(QDir().mkdir(dir1));
    QVERIFY(QDir().mkdir(dir2));
    QGCArchiveWatcher watcher;
    QVERIFY(watcher.watchDirectory(dir1));
    QVERIFY(watcher.watchDirectory(dir2));
    QCOMPARE(watcher.watchedDirectories().size(), 2);
}

void QGCArchiveWatcherTest::_testClear()
{
    const QString dir1 = _tempDir.filePath("cleardir1");
    const QString dir2 = _tempDir.filePath("cleardir2");
    QVERIFY(QDir().mkdir(dir1));
    QVERIFY(QDir().mkdir(dir2));
    QGCArchiveWatcher watcher;
    QVERIFY(watcher.watchDirectory(dir1));
    QVERIFY(watcher.watchDirectory(dir2));
    QCOMPARE(watcher.watchedDirectories().size(), 2);
    watcher.clear();
    QVERIFY(watcher.watchedDirectories().isEmpty());
}

// ============================================================================
// Archive detection tests
// ============================================================================
void QGCArchiveWatcherTest::_testScanDirectory()
{
    // Create test archives in temp directory
    _createTestArchive(_tempDir.filePath("test1.zip"));
    _createTestCompressedFile(_tempDir.filePath("test2.gz"));
    // Create a non-archive file
    QFile nonArchive(_tempDir.filePath("readme.txt"));
    QVERIFY(nonArchive.open(QIODevice::WriteOnly));
    nonArchive.write("not an archive");
    nonArchive.close();
    QGCArchiveWatcher watcher;
    watcher.setFilterMode(QGCArchiveWatcher::FilterMode::Both);
    const QStringList archives = watcher.scanDirectory(_tempDir.path());
    QCOMPARE(archives.size(), 2);
}

void QGCArchiveWatcherTest::_testArchiveDetectedSignal()
{
    QGCArchiveWatcher watcher;
    watcher.setDebounceDelay(50);  // Short debounce for testing
    watcher.setAutoDecompress(false);
    QSignalSpy spy(&watcher, &QGCArchiveWatcher::archiveDetected);
    QVERIFY(watcher.watchDirectory(_tempDir.path()));
    // Copy archive to watched directory (simulates file appearing)
    const QString archivePath = _tempDir.filePath("detected.zip");
    _createTestArchive(archivePath);
    // Wait for detection
    QVERIFY_SIGNAL_WAIT(spy, TestTimeout::shortMs());
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toString(), archivePath);
    QCOMPARE(spy.at(0).at(1).value<QGCCompression::Format>(), QGCCompression::Format::ZIP);
}

void QGCArchiveWatcherTest::_testFilterModeArchivesOnly()
{
    QGCArchiveWatcher watcher;
    watcher.setFilterMode(QGCArchiveWatcher::FilterMode::Archives);
    // Create both archive and compressed file
    _createTestArchive(_tempDir.filePath("archive.zip"));
    _createTestCompressedFile(_tempDir.filePath("compressed.gz"));
    const QStringList detected = watcher.scanDirectory(_tempDir.path());
    // Should only detect ZIP, not .gz
    QCOMPARE(detected.size(), 1);
    QVERIFY(detected.at(0).endsWith(".zip"));
}

void QGCArchiveWatcherTest::_testFilterModeCompressedOnly()
{
    QGCArchiveWatcher watcher;
    watcher.setFilterMode(QGCArchiveWatcher::FilterMode::Compressed);
    // Create both archive and compressed file
    _createTestArchive(_tempDir.filePath("archive.zip"));
    _createTestCompressedFile(_tempDir.filePath("compressed.gz"));
    const QStringList detected = watcher.scanDirectory(_tempDir.path());
    // Should only detect .gz, not ZIP
    QCOMPARE(detected.size(), 1);
    QVERIFY(detected.at(0).endsWith(".gz"));
}

void QGCArchiveWatcherTest::_testFilterModeBoth()
{
    QGCArchiveWatcher watcher;
    watcher.setFilterMode(QGCArchiveWatcher::FilterMode::Both);
    // Create both archive and compressed file
    _createTestArchive(_tempDir.filePath("archive.zip"));
    _createTestCompressedFile(_tempDir.filePath("compressed.gz"));
    const QStringList detected = watcher.scanDirectory(_tempDir.path());
    // Should detect both
    QCOMPARE(detected.size(), 2);
}

// ============================================================================
// Auto-decompress tests
// ============================================================================
void QGCArchiveWatcherTest::_testAutoDecompressArchive()
{
    QGCArchiveWatcher watcher;
    watcher.setDebounceDelay(50);
    watcher.setAutoDecompress(true);
    watcher.setOutputDirectory(_outputDirPath);
    QSignalSpy extractionSpy(&watcher, &QGCArchiveWatcher::extractionComplete);
    QSignalSpy progressSpy(&watcher, &QGCArchiveWatcher::progressChanged);
    QVERIFY(watcher.watchDirectory(_tempDir.path()));
    // Copy archive to watched directory
    const QString archivePath = _tempDir.filePath("auto_extract.zip");
    _createTestArchive(archivePath);
    // Wait for extraction to complete
    QVERIFY_SIGNAL_WAIT(extractionSpy, TestTimeout::mediumMs());
    QCOMPARE(extractionSpy.count(), 1);
    QCOMPARE(extractionSpy.at(0).at(0).toString(), archivePath);
    QVERIFY(extractionSpy.at(0).at(2).toBool());  // success
    // Verify file was extracted
    QVERIFY(QFileInfo::exists(QDir(_outputDirPath).filePath("manifest.json")));
}

void QGCArchiveWatcherTest::_testAutoDecompressCompressedFile()
{
    QGCArchiveWatcher watcher;
    watcher.setDebounceDelay(50);
    watcher.setAutoDecompress(true);
    watcher.setOutputDirectory(_outputDirPath);
    QSignalSpy extractionSpy(&watcher, &QGCArchiveWatcher::extractionComplete);
    QVERIFY(watcher.watchDirectory(_tempDir.path()));
    // Copy compressed file to watched directory
    const QString compressedPath = _tempDir.filePath("auto_decompress.json.gz");
    _createTestCompressedFile(compressedPath);
    // Wait for decompression to complete
    QVERIFY_SIGNAL_WAIT(extractionSpy, TestTimeout::mediumMs());
    QCOMPARE(extractionSpy.count(), 1);
    QCOMPARE(extractionSpy.at(0).at(0).toString(), compressedPath);
    QVERIFY(extractionSpy.at(0).at(2).toBool());  // success
    // Verify file was decompressed
    QVERIFY(QFileInfo::exists(QDir(_outputDirPath).filePath("auto_decompress.json")));
}

void QGCArchiveWatcherTest::_testRemoveAfterExtraction()
{
    QGCArchiveWatcher watcher;
    watcher.setDebounceDelay(50);
    watcher.setAutoDecompress(true);
    watcher.setRemoveAfterExtraction(true);
    watcher.setOutputDirectory(_outputDirPath);

    QSignalSpy extractionSpy(&watcher, &QGCArchiveWatcher::extractionComplete);
    QVERIFY(watcher.watchDirectory(_tempDir.path()));

    const QString archivePath = _tempDir.filePath("remove_after_extract.zip");
    _createTestArchive(archivePath);

    QVERIFY_SIGNAL_WAIT(extractionSpy, TestTimeout::mediumMs());
    QCOMPARE(extractionSpy.count(), 1);
    QVERIFY(extractionSpy.at(0).at(2).toBool());
    QVERIFY(!QFile::exists(archivePath));
}

void QGCArchiveWatcherTest::_testCancelExtractionResetsState()
{
    QGCArchiveWatcher watcher;
    watcher.setDebounceDelay(50);
    watcher.setAutoDecompress(true);
    watcher.setOutputDirectory(_outputDirPath);

    QSignalSpy extractionSpy(&watcher, &QGCArchiveWatcher::extractionComplete);
    QVERIFY(watcher.watchDirectory(_tempDir.path()));

    const QString archivePath = _tempDir.filePath("cancel_extract.zip");
    _createTestArchive(archivePath);

    QVERIFY_TRUE_WAIT(watcher.isExtracting() || extractionSpy.count() > 0, TestTimeout::shortMs());
    watcher.cancelExtraction();

    QVERIFY_TRUE_WAIT(!watcher.isExtracting() && watcher.progress() == 0.0, TestTimeout::shortMs());
    // State is already settled (not extracting, progress == 0). A quarter-second
    // is ample to catch any stray queued completion signal without burning a
    // full shortMs() budget — QVERIFY_NO_SIGNAL_WAIT always waits the full timeout.
    QVERIFY_NO_SIGNAL_WAIT(extractionSpy, 250);
    QVERIFY(extractionSpy.count() <= 1);
}

// ============================================================================
// Error handling
// ============================================================================
void QGCArchiveWatcherTest::_testWatchNonExistentDirectory()
{
    QGCArchiveWatcher watcher;
    expectLogMessage("Utilities.QGCArchiveWatcher", QtWarningMsg, QRegularExpression("watchDirectory: not a directory:"));
    QVERIFY(!watcher.watchDirectory("/nonexistent/path/to/directory"));
    verifyExpectedLogMessage();
    QVERIFY(watcher.watchedDirectories().isEmpty());
}

void QGCArchiveWatcherTest::_testWatchEmptyPath()
{
    QGCArchiveWatcher watcher;
    expectLogMessage("Utilities.QGCArchiveWatcher", QtWarningMsg, QRegularExpression("watchDirectory: empty path"));
    QVERIFY(!watcher.watchDirectory(QString()));
    verifyExpectedLogMessage();
    QVERIFY(watcher.watchedDirectories().isEmpty());
}

UT_REGISTER_TEST_LIGHTWEIGHT(QGCArchiveWatcherTest, TestLabel::Unit, TestLabel::Utilities)
