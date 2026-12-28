#include "ComponentInformationCacheTest.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>
#include <QtCore/QUuid>

#include "ComponentInformationCache.h"
#include "Fixtures/FileFixtures.h"
#include "UnitTest.h"

ComponentInformationCacheTest::ComponentInformationCacheTest()
{
    const QString uniqueSuffix = QStringLiteral("%1_%2").arg(QCoreApplication::applicationPid()).arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    const QString tempRoot = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    _cacheDir = tempRoot + QLatin1String("/QGCCacheTest_") + uniqueSuffix;
    _tmpFilesDir = tempRoot + QLatin1String("/QGCTestFiles_") + uniqueSuffix;
    _cleanup();
}

void ComponentInformationCacheTest::_setup()
{
    QDir d;
    QVERIFY(d.mkpath(_tmpFilesDir));
    _tmpFiles.clear();
    for (int i = 0; i < 30; ++i) {
        TmpFile t;
        t.content = QString::asprintf("%i", i);
        t.path = _tmpFilesDir + "/" + t.content + ".txt";
        t.cacheTag = QString::asprintf("_tag_%08i_xy", i);
        QFile f(t.path);
        if (f.open(QIODevice::WriteOnly)) {
            (void) f.write(t.content.toUtf8().constData(), t.content.toUtf8().size());
            f.close();
        } else {
            qWarning() << "Error opening file" << f.fileName();
        }
        _tmpFiles.push_back(t);
    }
}

void ComponentInformationCacheTest::_cleanup()
{
    QDir t(_tmpFilesDir);
    t.removeRecursively();
    QDir d(_cacheDir);
    d.removeRecursively();
}

void ComponentInformationCacheTest::_basic_test()
{
    _setup();
    ComponentInformationCache cache(_cacheDir, 10);
    QDir cacheDir(_cacheDir);
    QVERIFY(cacheDir.exists());
    _tmpFiles[0].cachedPath = cache.insert(_tmpFiles[0].cacheTag, _tmpFiles[0].path);
    QVERIFY(!_tmpFiles[0].cachedPath.isEmpty());
    QVERIFY(QFile(_tmpFiles[0].cachedPath).exists());
    QVERIFY(!QFile(_tmpFiles[0].path).exists());
    QVERIFY(cache.access(_tmpFiles[0].cacheTag) == _tmpFiles[0].cachedPath);
    QFile f(_tmpFiles[0].cachedPath);
    QVERIFY(f.open(QFile::ReadOnly | QFile::Text));
    QTextStream in(&f);
    QVERIFY(in.readAll() == _tmpFiles[0].content);
    f.close();  // Windows keeps an open file, which the next test would find in its cache
    _cleanup();
}

void ComponentInformationCacheTest::_lru_test()
{
    _setup();
    ComponentInformationCache cache(_cacheDir, 3);
    auto insert = [&](int idx) {
        _tmpFiles[idx].cachedPath = cache.insert(_tmpFiles[idx].cacheTag, _tmpFiles[idx].path);
        QVERIFY(!_tmpFiles[idx].cachedPath.isEmpty());
    };
    insert(1);
    insert(3);
    insert(0);
    QVERIFY(cache.access(_tmpFiles[0].cacheTag) == _tmpFiles[0].cachedPath);
    QVERIFY(cache.access(_tmpFiles[1].cacheTag) == _tmpFiles[1].cachedPath);
    QVERIFY(cache.access(_tmpFiles[3].cacheTag) == _tmpFiles[3].cachedPath);
    insert(4);
    QVERIFY(cache.access(_tmpFiles[0].cacheTag) == "");
    QVERIFY(cache.access(_tmpFiles[1].cacheTag) == _tmpFiles[1].cachedPath);
    QVERIFY(cache.access(_tmpFiles[3].cacheTag) == _tmpFiles[3].cachedPath);
    QVERIFY(cache.access(_tmpFiles[4].cacheTag) == _tmpFiles[4].cachedPath);
    QVERIFY(cache.access(_tmpFiles[3].cacheTag) == _tmpFiles[3].cachedPath);
    QVERIFY(cache.access(_tmpFiles[1].cacheTag) == _tmpFiles[1].cachedPath);
    QVERIFY(cache.access(_tmpFiles[3].cacheTag) == _tmpFiles[3].cachedPath);
    insert(5);
    QVERIFY(cache.access(_tmpFiles[4].cacheTag) == "");
    QVERIFY(cache.access(_tmpFiles[1].cacheTag) == _tmpFiles[1].cachedPath);
    QVERIFY(cache.access(_tmpFiles[3].cacheTag) == _tmpFiles[3].cachedPath);
    QVERIFY(cache.access(_tmpFiles[5].cacheTag) == _tmpFiles[5].cachedPath);
    QVERIFY(cache.access(_tmpFiles[3].cacheTag) == _tmpFiles[3].cachedPath);
    insert(6);
    insert(7);
    QVERIFY(cache.access(_tmpFiles[4].cacheTag) == "");
    QVERIFY(cache.access(_tmpFiles[1].cacheTag) == "");
    QVERIFY(cache.access(_tmpFiles[5].cacheTag) == "");
    QVERIFY(cache.access(_tmpFiles[3].cacheTag) == _tmpFiles[3].cachedPath);
    QVERIFY(cache.access(_tmpFiles[6].cacheTag) == _tmpFiles[6].cachedPath);
    QVERIFY(cache.access(_tmpFiles[7].cacheTag) == _tmpFiles[7].cachedPath);
    _cleanup();
}

void ComponentInformationCacheTest::_multi_test()
{
    _setup();
    auto insert = [&](ComponentInformationCache& cache, int idx) {
        _tmpFiles[idx].cachedPath = cache.insert(_tmpFiles[idx].cacheTag, _tmpFiles[idx].path);
        QVERIFY(!_tmpFiles[idx].cachedPath.isEmpty());
    };
    {
        ComponentInformationCache cache(_cacheDir, 5);
        for (int i = 0; i < 5; ++i) {
            insert(cache, i);
            QVERIFY(cache.access(_tmpFiles[i].cacheTag) == _tmpFiles[i].cachedPath);
        }
        QVERIFY(cache.access(_tmpFiles[1].cacheTag) == _tmpFiles[1].cachedPath);
    }
    {
        // reduce cache size and ensure oldest entries are evicted
        ComponentInformationCache cache(_cacheDir, 3);
        QVERIFY(cache.access(_tmpFiles[0].cacheTag) == "");
        QVERIFY(cache.access(_tmpFiles[1].cacheTag) == _tmpFiles[1].cachedPath);
        QVERIFY(cache.access(_tmpFiles[2].cacheTag) == "");
        QVERIFY(cache.access(_tmpFiles[3].cacheTag) == _tmpFiles[3].cachedPath);
        QVERIFY(cache.access(_tmpFiles[4].cacheTag) == _tmpFiles[4].cachedPath);
        insert(cache, 10);
        QVERIFY(cache.access(_tmpFiles[1].cacheTag) == "");
        QVERIFY(cache.access(_tmpFiles[10].cacheTag) == _tmpFiles[10].cachedPath);
    }
    _cleanup();
}

// QGC can exit after writing a part of the data, before it writes the meta file
void ComponentInformationCacheTest::_insertReplacesIncompleteEntry()
{
    _setup();
    ComponentInformationCache cache(_cacheDir, 10);
    const TmpFile& file = _tmpFiles[0];
    const QString cachedPath = cache.insert(file.cacheTag, file.path);
    QVERIFY(TestFixtures::writeFile(cachedPath, "Cut off"));
    const QStringList metaFiles = QDir(_cacheDir).entryList({file.cacheTag + QStringLiteral("*.meta")}, QDir::Files);
    QCOMPARE(metaFiles.count(), 1);
    QVERIFY(QFile::remove(QDir(_cacheDir).filePath(metaFiles.first())));

    ComponentInformationCache nextRun(_cacheDir, 10);
    QCOMPARE(nextRun.access(file.cacheTag), QString());
    QVERIFY(TestFixtures::writeFile(file.path, file.content.toUtf8()));
    QCOMPARE(nextRun.insert(file.cacheTag, file.path), cachedPath);
    QCOMPARE(TestFixtures::readFile(cachedPath), file.content.toUtf8());
    QCOMPARE(nextRun.access(file.cacheTag), cachedPath);
    QVERIFY(!QFile::exists(file.path));
    _cleanup();
}

// The caller gets no path back, so nothing else could remove the file
void ComponentInformationCacheTest::_failedInsertRemovesFile()
{
    _setup();
    ComponentInformationCache cache(_cacheDir, 10);
    const TmpFile& file = _tmpFiles[0];
    // A folder with the name of the data file cannot be replaced by it
    QVERIFY(QDir(_cacheDir).mkpath(file.cacheTag + QStringLiteral(".cache")));

    expectLogMessage("Utilities.QGCFileHelper", QtWarningMsg, QRegularExpression(QStringLiteral("atomicWrite: failed to open")));
    QCOMPARE(cache.insert(file.cacheTag, file.path), QString());
    verifyExpectedLogMessage();
    QVERIFY(!QFile::exists(file.path));
    _cleanup();
}

UT_REGISTER_TEST_LIGHTWEIGHT(ComponentInformationCacheTest)
