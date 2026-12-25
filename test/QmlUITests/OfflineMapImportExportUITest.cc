#include "OfflineMapImportExportUITest.h"

#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

#include "ArchiveFixtures.h"
#include "FileFixtures.h"
#include "QGCCachedTileSet.h"
#include "QGCFileDialogController.h"
#include "QGCMapEngineManager.h"

UT_REGISTER_TEST(OfflineMapImportExportUITest)

void OfflineMapImportExportUITest::_exportedSetRoundTripsThroughImport_data()
{
    QTest::addColumn<bool>("zipped");

    QTest::newRow("as exported") << false;
    QTest::newRow("zipped") << true;
}

void OfflineMapImportExportUITest::_exportedSetRoundTripsThroughImport()
{
    QFETCH(bool, zipped);

    // The test skips the file dialog itself, which would show only the files that its filters name
    const auto dialogOffersZip = [this]() {
        const QQuickItem* const dialog = findItem(_rootItem, QStringLiteral("offlineMaps_fileDialog"));
        return dialog && dialog->property("nameFilters").toStringList().join(' ').contains(QStringLiteral("*.zip"));
    };

    SeededTileSet spec;
    spec.name = uniqueSetName(QStringLiteral("UITest Export"));
    const quint64 setID = seedTileSet(spec);
    QVERIFY(setID != 0);

    const QString exportPath = tempFilePath(QStringLiteral("exported_sets.qgctiledb"));

    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QGCMapEngineManager* const manager = QGCMapEngineManager::instance();

    // Export the seeded set through the selection dialog and the (shimmed) file dialog
    QVERIFY(clickButtonScrolled(QStringLiteral("offlineMaps_exportButton"), QStringLiteral("settingsPageFlickable")));
    QVERIFY(waitForDialog(QStringLiteral("Export Selected Tile Sets")));
    QVERIFY(clickButton(QStringLiteral("offlineMaps_exportCheckbox_") + spec.name));
    QGCFileDialogController::setTestNextFileForAccept(exportPath);
    QVERIFY(acceptDialog());
    QTRY_COMPARE_WITH_TIMEOUT(manager->importAction(), QGCMapEngineManager::ImportAction::ActionDone, TestTimeout::longMs());
    QVERIFY2(QFile::exists(exportPath), "exported file not written");
    QVERIFY(!dialogOffersZip());
    QVERIFY2(manager->errorMessage().isEmpty(), qPrintable(manager->errorMessage()));

    // Gone after a delete, the set comes back through the import
    QGCCachedTileSet* const listed = listedSetByName(spec.name);
    QVERIFY(listed);
    manager->deleteTileSet(listed);
    untrackSet(setID);
    QTRY_VERIFY2_WITH_TIMEOUT(!listedSetByName(spec.name), "deleted set still listed", TestTimeout::mediumMs());

    QVERIFY(clickButtonScrolled(QStringLiteral("offlineMaps_importButton"), QStringLiteral("settingsPageFlickable")));
    QVERIFY(waitForDialog(QStringLiteral("Import TileSets")));
    QVERIFY(clickButton(QStringLiteral("offlineMaps_importReplaceRadio")));
    QTRY_COMPARE_WITH_TIMEOUT(manager->property("importReplace").toBool(), true, TestTimeout::mediumMs());
    QString importPath = exportPath;
    if (zipped) {
        importPath =
            writeTempFile(QStringLiteral("exported_sets.zip"), ArchiveFixtures::makeZip({{.name = "exported_sets.qgctiledb", .data = TestFixtures::readFile(exportPath)}}));
    }
    QGCFileDialogController::setTestNextFileForAccept(importPath);
    QVERIFY(acceptDialog());
    QTRY_COMPARE_WITH_TIMEOUT(manager->importAction(), QGCMapEngineManager::ImportAction::ActionDone, TestTimeout::longMs());
    QVERIFY2(manager->errorMessage().isEmpty(), qPrintable(manager->errorMessage()));
    QVERIFY(dialogOffersZip());

    QGCCachedTileSet* imported = nullptr;
    QTRY_VERIFY2_WITH_TIMEOUT((imported = listedSetByName(spec.name)) != nullptr, "imported set not listed", TestTimeout::mediumMs());
    trackSetForCleanup(imported->id());
    QVERIFY(findVisibleItemScrolled(QStringLiteral("offlineMaps_setRow_") + spec.name, QStringLiteral("settingsPageFlickable")));

    stopUI();
}

void OfflineMapImportExportUITest::_importErrorShowsErrorDialog()
{
    const QString bogusPath = tempFilePath(QStringLiteral("bogus.qgctiledb"));
    {
        QVERIFY(TestFixtures::writeFile(bogusPath, QByteArrayLiteral("not a tile database")));
    }

    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));

    QVERIFY(clickButtonScrolled(QStringLiteral("offlineMaps_importButton"), QStringLiteral("settingsPageFlickable")));
    QVERIFY(waitForDialog(QStringLiteral("Import TileSets")));
    // The worker warns while it fails to read the bogus file, before the error reaches the dialog
    expectLogMessage("MapTiles.QGCTileCacheDatabase", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to count the tiles an import leaves out")));
    expectLogMessage("MapTiles.QGCTileCacheDatabase", QtWarningMsg, QRegularExpression(QStringLiteral("Failed to find the tile sets an import leaves out")));
    // The manager logs the task error once per connected consumer: count is an implementation detail
    ignoreLogMessage("MapTiles.QGCMapEngineManager", QtWarningMsg, QRegularExpression(QStringLiteral("taskImport")));
    QGCFileDialogController::setTestNextFileForAccept(bogusPath);
    QVERIFY(acceptDialog());

    QVERIFY(waitForDialog(QStringLiteral("Error Message")));
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QVERIFY2(!QGCMapEngineManager::instance()->errorMessage().isEmpty(), "no error message set");
    QVERIFY(rejectDialog());

    stopUI();
}
