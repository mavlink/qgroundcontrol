#include "QGCFileDialogControllerTest.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtTest/QSignalSpy>

#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif

#include "FileFixtures.h"
#include "QGCFileDialogController.h"

void QGCFileDialogControllerTest::_importFile_test_data()
{
    QTest::addColumn<QString>("fileName");
    QTest::addColumn<QStringList>("nameFilters");
    QTest::addColumn<QString>("importedName");  // Empty: not accepted

    const QStringList filters{QStringLiteral("*.osm"), QStringLiteral("*.kml")};
    QTest::newRow("accepted type") << "my area.osm" << filters << "my area.osm";
    QTest::newRow("other case") << "AREA.KML" << filters << "AREA.KML";
    QTest::newRow("other type") << "area.osm.bak" << filters << QString();
    QTest::newRow("any type") << "area.bak" << QStringList() << "area.bak";
    QTest::newRow("name taken twice") << "taken.v1.osm" << filters << "taken.v1_2.osm";
    QTest::newRow("name without suffix taken") << "taken" << QStringList() << "taken_1";
}

void QGCFileDialogControllerTest::_importFile_test()
{
    QFETCH(const QString, fileName);
    QFETCH(const QStringList, nameFilters);
    QFETCH(const QString, importedName);

    const QDir folder(tempFilePath(QStringLiteral("folder")));
    QVERIFY(QDir().mkpath(folder.path()));
    const QStringList takenNames{QStringLiteral("taken"), QStringLiteral("taken.v1.osm"), QStringLiteral("taken.v1_1.osm")};
    for (const QString& takenName : takenNames) {
        QVERIFY(TestFixtures::writeFile(folder.filePath(takenName), QByteArrayLiteral("taken")));
    }
    // More than one buffer
    const QByteArray content(300000, 'x');
    const QString sourcePath = tempFilePath(fileName);
    QVERIFY(TestFixtures::writeFile(sourcePath, content));

    QGCFileDialogController controller;
    QSignalSpy importedSpy(&controller, &QGCFileDialogController::fileImported);
    QSignalSpy failedSpy(&controller, &QGCFileDialogController::importFailed);
    controller.importFiles({QUrl::fromLocalFile(sourcePath)}, folder.path(), nameFilters);
    QTRY_VERIFY_WITH_TIMEOUT(!importedSpy.isEmpty() || !failedSpy.isEmpty(), TestTimeout::mediumMs());
    QVERIFY(!controller.importing());

    QStringList expectedNames = takenNames;
    if (importedName.isEmpty()) {
        QCOMPARE(failedSpy.size(), 1);
    } else {
        QCOMPARE(importedSpy.size(), 1);
        const QString importedPath = importedSpy.first().first().toString();
        QCOMPARE(importedPath, folder.filePath(importedName));
        QFile imported(importedPath);
        QVERIFY(imported.open(QIODevice::ReadOnly));
        QCOMPARE(imported.readAll(), content);
        expectedNames.append(importedName);
    }
    QCOMPARE(folder.entryList(QDir::Files).size(), expectedNames.size());
    QVERIFY(QFile::exists(sourcePath));
}

void QGCFileDialogControllerTest::_importFileFailure_test()
{
    const QUrl missingFile = QUrl::fromLocalFile(tempFilePath(QStringLiteral("missing.osm")));
    QGCFileDialogController controller;
    QSignalSpy failedSpy(&controller, &QGCFileDialogController::importFailed);

    expectLogMessage("QMLControls.QGCFileDialogController", QtWarningMsg, QRegularExpression(QStringLiteral("Import folder does not exist")));
    controller.importFiles({missingFile}, tempFilePath(QStringLiteral("missing")), {});
    verifyExpectedLogMessage();
    QCOMPARE(failedSpy.size(), 1);

    expectLogMessage("QMLControls.QGCFileDialogController", QtWarningMsg, QRegularExpression(QStringLiteral("Could not open the file to import")));
    controller.importFiles({missingFile}, tempDirPath(), {});
    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.size(), 2, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QVERIFY(!controller.importing());

    expectLogMessage("QMLControls.QGCFileDialogController", QtWarningMsg, QRegularExpression(QStringLiteral("returned no file")));
    controller.importFiles({}, tempDirPath(), {});
    verifyExpectedLogMessage();
    QCOMPARE(failedSpy.size(), 3);
}

void QGCFileDialogControllerTest::_importShapefile_test_data()
{
    QTest::addColumn<QStringList>("pickedNames");
    QTest::addColumn<QStringList>("takenNames");
    QTest::addColumn<QStringList>("importedNames");  // Empty: not accepted

    const QStringList complete{QStringLiteral("area.prj"), QStringLiteral("area.shp"), QStringLiteral("area.shx")};
    QTest::newRow("complete") << complete << QStringList() << complete;
    QTest::newRow("other files too") << (complete + QStringList{"area.dbf", "other.prj"}) << QStringList() << complete;
    QTest::newRow("upper case") << QStringList{"AREA.PRJ", "AREA.SHP", "AREA.SHX"} << QStringList() << QStringList{"AREA.prj", "AREA.shp", "AREA.shx"};
    QTest::newRow("one name taken") << complete << QStringList{"area.prj"} << QStringList{"area_1.prj", "area_1.shp", "area_1.shx"};
    QTest::newRow("alone") << QStringList{"area.shp"} << QStringList() << QStringList();
    QTest::newRow("no projection") << QStringList{"area.shp", "area.shx"} << QStringList() << QStringList();
    QTest::newRow("projection of another") << QStringList{"area.shp", "area.shx", "other.prj"} << QStringList() << QStringList();
    QTest::newRow("two") << (complete + QStringList{"other.kml"}) << QStringList() << QStringList();
}

void QGCFileDialogControllerTest::_importShapefile_test()
{
    QFETCH(const QStringList, pickedNames);
    QFETCH(const QStringList, takenNames);
    QFETCH(const QStringList, importedNames);

    const QDir folder(tempFilePath(QStringLiteral("folder")));
    QVERIFY(QDir().mkpath(folder.path()));
    for (const QString& takenName : takenNames) {
        QVERIFY(TestFixtures::writeFile(folder.filePath(takenName), QByteArrayLiteral("taken")));
    }
    QList<QUrl> urls;
    for (const QString& pickedName : pickedNames) {
        QVERIFY(TestFixtures::writeFile(tempFilePath(pickedName), pickedName.toLower().toUtf8()));
        urls.append(QUrl::fromLocalFile(tempFilePath(pickedName)));
    }

    QGCFileDialogController controller;
    QSignalSpy importedSpy(&controller, &QGCFileDialogController::fileImported);
    QSignalSpy failedSpy(&controller, &QGCFileDialogController::importFailed);
    controller.importFiles(urls, folder.path(), {QStringLiteral("*.kml"), QStringLiteral("*.shp")});
    QTRY_VERIFY_WITH_TIMEOUT(!importedSpy.isEmpty() || !failedSpy.isEmpty(), TestTimeout::mediumMs());

    QStringList expectedNames = takenNames + importedNames;
    expectedNames.sort();
    QCOMPARE(folder.entryList(QDir::Files | QDir::Hidden, QDir::Name), expectedNames);
    if (importedNames.isEmpty()) {
        QCOMPARE(failedSpy.size(), 1);
        return;
    }
    const QString importedPath = importedSpy.first().first().toString();
    QCOMPARE(importedPath, folder.filePath(importedNames[1]));
    for (const QString& importedName : importedNames) {
        QCOMPARE(TestFixtures::readFile(folder.filePath(importedName)), "area." + QFileInfo(importedName).suffix().toUtf8());
    }

    // Its companions are not listed, so they go with it
    QGCFileDialogController::deleteFile(importedPath);
    QCOMPARE(folder.entryList(QDir::Files), takenNames);
}

// The name is free when the import starts, but not anymore when it is done
void QGCFileDialogControllerTest::_importKeepsFileSavedMeanwhile_test()
{
#ifdef Q_OS_UNIX
    const QDir folder(tempFilePath(QStringLiteral("folder")));
    QVERIFY(QDir().mkpath(folder.path()));
    const QString pipePath = tempFilePath(QStringLiteral("area.osm"));
    QCOMPARE(::mkfifo(QFile::encodeName(pipePath).constData(), 0600), 0);
    QFile pipe(pipePath);
    QVERIFY(pipe.open(QIODevice::ReadWrite | QIODevice::Unbuffered));

    QGCFileDialogController controller;
    QSignalSpy importedSpy(&controller, &QGCFileDialogController::fileImported);
    controller.importFiles({QUrl::fromLocalFile(pipePath)}, folder.path(), {QStringLiteral("*.osm")});
    // More than a pipe holds, so the import has read a part of it afterwards
    const QByteArray content(300000, 'x');
    QCOMPARE(pipe.write(content), content.size());
    QVERIFY(TestFixtures::writeFile(folder.filePath(QStringLiteral("area.osm")), QByteArrayLiteral("saved")));
    pipe.close();

    QTRY_COMPARE_WITH_TIMEOUT(importedSpy.size(), 1, TestTimeout::mediumMs());
    QCOMPARE(importedSpy.first().first().toString(), folder.filePath(QStringLiteral("area_1.osm")));
    QCOMPARE(TestFixtures::readFile(folder.filePath(QStringLiteral("area_1.osm"))), content);
    QCOMPARE(TestFixtures::readFile(folder.filePath(QStringLiteral("area.osm"))), QByteArrayLiteral("saved"));
#else
    QSKIP("Needs a named pipe");
#endif
}

UT_REGISTER_TEST(QGCFileDialogControllerTest)
