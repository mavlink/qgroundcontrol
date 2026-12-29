#include "QGCFileDialogControllerTest.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtTest/QSignalSpy>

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
    controller.importFile(QUrl::fromLocalFile(sourcePath), folder.path(), nameFilters);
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
    controller.importFile(missingFile, tempFilePath(QStringLiteral("missing")), {});
    verifyExpectedLogMessage();
    QCOMPARE(failedSpy.size(), 1);

    expectLogMessage("QMLControls.QGCFileDialogController", QtWarningMsg, QRegularExpression(QStringLiteral("Could not open the file to import")));
    controller.importFile(missingFile, tempDirPath(), {});
    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.size(), 2, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QVERIFY(!controller.importing());
}

UT_REGISTER_TEST(QGCFileDialogControllerTest)
