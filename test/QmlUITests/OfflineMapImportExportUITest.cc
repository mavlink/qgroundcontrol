#include "OfflineMapImportExportUITest.h"

#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>
#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

#include "QGCCachedTileSet.h"
#include "QGCFileDialogController.h"
#include "QGCMapEngineManager.h"

UT_REGISTER_TEST(OfflineMapImportExportUITest, TestLabel::Integration)

void OfflineMapImportExportUITest::_exportedSetRoundTripsThroughImport()
{
    SeededTileSet spec;
    spec.name = uniqueSetName(QStringLiteral("UITest Export"));
    const quint64 setID = seedTileSet(spec);
    QVERIFY(setID != 0);

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString exportPath = tempDir.filePath(QStringLiteral("exported_sets.qgctiledb"));

    startUI();
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QGCMapEngineManager* const manager = QGCMapEngineManager::instance();

    // Export the seeded set through the selection dialog and the (shimmed) file dialog
    QVERIFY(clickButtonScrolled(QStringLiteral("offlineMaps_exportButton"), QStringLiteral("settingsPageFlickable")));
    QVERIFY(waitForDialog(QStringLiteral("Export Selected Tile Sets")));
    QVERIFY(clickButton(QStringLiteral("offlineMaps_exportCheckbox_") + spec.name));
    QGCFileDialogController::setTestNextFileForAccept(exportPath);
    QVERIFY(acceptDialog());
    QTRY_COMPARE_WITH_TIMEOUT(manager->importAction(), QGCMapEngineManager::ImportAction::ActionDone, kActionTimeoutMs);
    QVERIFY2(QFile::exists(exportPath), "exported file not written");
    QVERIFY2(manager->errorMessage().isEmpty(), qPrintable(manager->errorMessage()));

    // Gone after a delete, the set comes back through the import
    QGCCachedTileSet* const listed = listedSetByName(spec.name);
    QVERIFY(listed);
    manager->deleteTileSet(listed);
    untrackSet(setID);
    QTRY_VERIFY2_WITH_TIMEOUT(!listedSetByName(spec.name), "deleted set still listed", kSettleTimeoutMs);

    QVERIFY(clickButtonScrolled(QStringLiteral("offlineMaps_importButton"), QStringLiteral("settingsPageFlickable")));
    QVERIFY(waitForDialog(QStringLiteral("Import TileSets")));
    QVERIFY(clickButton(QStringLiteral("offlineMaps_importReplaceRadio")));
    QTRY_COMPARE_WITH_TIMEOUT(manager->property("importReplace").toBool(), true, kSettleTimeoutMs);
    QGCFileDialogController::setTestNextFileForAccept(exportPath);
    QVERIFY(acceptDialog());
    QTRY_COMPARE_WITH_TIMEOUT(manager->importAction(), QGCMapEngineManager::ImportAction::ActionDone, kActionTimeoutMs);
    QVERIFY2(manager->errorMessage().isEmpty(), qPrintable(manager->errorMessage()));

    QGCCachedTileSet* imported = nullptr;
    QTRY_VERIFY2_WITH_TIMEOUT((imported = listedSetByName(spec.name)) != nullptr, "imported set not listed",
                              kSettleTimeoutMs);
    trackSetForCleanup(imported->id());
    QVERIFY(findVisibleItemScrolled(QStringLiteral("offlineMaps_setRow_") + spec.name,
                                    QStringLiteral("settingsPageFlickable")));

    stopUI();
}

void OfflineMapImportExportUITest::_importErrorShowsErrorDialog()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString bogusPath = tempDir.filePath(QStringLiteral("bogus.qgctiledb"));
    {
        QFile bogus(bogusPath);
        QVERIFY(bogus.open(QIODevice::WriteOnly));
        bogus.write("not a tile database");
    }

    startUI();
    if (QTest::currentTestFailed()) {
        return;
    }
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));

    QVERIFY(clickButtonScrolled(QStringLiteral("offlineMaps_importButton"), QStringLiteral("settingsPageFlickable")));
    QVERIFY(waitForDialog(QStringLiteral("Import TileSets")));
    // The worker warns while it fails to read the bogus file, before the error reaches the dialog
    expectLogMessage("QtLocationPlugin.QGCTileCacheDatabase", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Failed to count the tiles an import leaves out")));
    expectLogMessage("QtLocationPlugin.QGCTileCacheDatabase", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Failed to find the tile sets an import leaves out")));
    // The manager logs the task error once per connected consumer: count is an implementation detail
    ignoreLogMessage("QtLocationPlugin.QGCMapEngineManager", QtWarningMsg,
                     QRegularExpression(QStringLiteral("taskImport")));
    QGCFileDialogController::setTestNextFileForAccept(bogusPath);
    QVERIFY(acceptDialog());

    QVERIFY(waitForDialog(QStringLiteral("Error Message")));
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QVERIFY2(!QGCMapEngineManager::instance()->errorMessage().isEmpty(), "no error message set");
    QVERIFY(rejectDialog());

    stopUI();
}
