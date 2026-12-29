#include "OfflineMapUITestBase.h"

#include <QtCore/QDateTime>
#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

#include "ElevationMapProvider.h"
#include "Fact.h"
#include "GeoMapCamera.h"
#include "OfflineMapsSettings.h"
#include "QGCCacheTile.h"
#include "QGCCachedTileSet.h"
#include "QGCMapEngine.h"
#include "QGCMapEngineManager.h"
#include "QGCMapTasks.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "UnitTestTileGenerator.h"

void OfflineMapUITestBase::cleanup()
{
    // The editor may still be open and bound to a set about to be deleted: tear the UI down first
    stopUI();

    QGCMapEngineManager* const manager = QGCMapEngineManager::instance();
    manager->setTileSetNetworkManagerForTest(nullptr);
    if (!_createdSetIDs.isEmpty()) {
        for (const quint64 setID : std::as_const(_createdSetIDs)) {
            QGCDeleteTileSetTask* const deleteTask = new QGCDeleteTileSetTask(setID);
            if (!getQGCMapEngine()->addTask(deleteTask)) {
                deleteTask->deleteLater();
                qWarning() << "cleanup could not queue tile set deletion" << setID;
            }
        }
        manager->removeDeletedTileSets(_createdSetIDs);
        (void) UnitTestTileGenerator::waitForTileCache();
        _createdSetIDs.clear();
    }
    manager->resetAction();
    manager->setErrorMessage(QString());
    (void) manager->setProperty("importReplace", false);
    (void) manager->setProperty("fetchElevation", true);

    OfflineMapsSettings* const settings = SettingsManager::instance()->offlineMapsSettings();
    for (Fact* const fact : {settings->minZoomLevelDownload(), settings->maxZoomLevelDownload(), settings->maxTilesForDownload(), settings->maxElevationTilesForDownload()}) {
        fact->setRawValue(fact->rawDefaultValue());
    }

    QmlUITestBase::cleanup();
}

quint64 OfflineMapUITestBase::seedTileSet(const SeededTileSet& spec)
{
    getQGCMapEngine()->ensureInitialized();

    QGCCachedTileSet* const set = new QGCCachedTileSet(spec.name);
    const QString type = spec.elevation ? QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey) : spec.mapType;
    set->setMapTypeStr(type);
    set->setType(type);
    set->setTopleftLat(spec.topLeftLat);
    set->setTopleftLon(spec.topLeftLon);
    set->setBottomRightLat(spec.bottomRightLat);
    set->setBottomRightLon(spec.bottomRightLon);
    set->setMinZoom(spec.minZoom);
    set->setMaxZoom(spec.maxZoom);
    set->setTotalTileCount(spec.totalTileCount);

    bool saved = false;
    QObject receiver;
    QGCCreateTileSetTask* const task = new QGCCreateTileSetTask(set);
    (void) QObject::connect(task, &QGCCreateTileSetTask::tileSetSaved, &receiver, [&saved]() { saved = true; });
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();  // deletes the tile set it did not save
        QTest::qFail("seedTileSet: tile cache rejected the create task", __FILE__, __LINE__);
        return 0;
    }
    if (!UnitTest::waitForCondition([&saved]() { return saved; }, TestTimeout::mediumMs(), QStringLiteral("seeded tile set saved"))) {
        // The set is deliberately leaked: the queued task may still run on the cache worker,
        // which writes to the set or deletes it (unsaved) with the task — deleting here would race
        QTest::qFail("seedTileSet: tile set was not saved", __FILE__, __LINE__);
        return 0;
    }
    const quint64 setID = set->id();
    _createdSetIDs.append(setID);

    for (int i = 0; i < spec.savedTileCount; i++) {
        const QString hash = spec.name + QStringLiteral("_seeded_tile_") + QString::number(i);
        QGCCacheTile* const tile = new QGCCacheTile(hash, QByteArray(64, 'T'), QStringLiteral("png"), type, setID);
        QGCSaveTileTask* const saveTask = new QGCSaveTileTask(tile);
        if (!getQGCMapEngine()->addTask(saveTask)) {
            saveTask->deleteLater();  // deletes the tile it did not save
            QTest::qFail("seedTileSet: tile cache rejected a tile save", __FILE__, __LINE__);
            delete set;
            return 0;
        }
    }
    if (!UnitTestTileGenerator::waitForTileCache()) {
        QTest::qFail("seedTileSet: tile cache did not settle", __FILE__, __LINE__);
        delete set;
        return 0;
    }
    delete set;  // the page lists its own object for the set
    return setID;
}

QGCCachedTileSet* OfflineMapUITestBase::listedSetByName(const QString& name)
{
    QmlObjectListModel* const tileSets = QGCMapEngineManager::instance()->tileSets();
    for (int i = 0; i < tileSets->count(); i++) {
        QGCCachedTileSet* const tileSet = qobject_cast<QGCCachedTileSet*>(tileSets->get(i));
        if (tileSet && (tileSet->name() == name)) {
            return tileSet;
        }
    }
    return nullptr;
}

QQuickItem* OfflineMapUITestBase::openAddNewSet()
{
    if (!clickButtonScrolled(QStringLiteral("offlineMaps_addButton"), QStringLiteral("settingsPageFlickable"))) {
        QTest::qFail("Add New Set button not clicked", __FILE__, __LINE__);
        return nullptr;
    }
    return offlineMapEditor();
}

QQuickItem* OfflineMapUITestBase::openSetInfo(const QString& setName)
{
    // The page fetches its sets from the tile cache worker, and findVisibleItemScrolled hardly waits for a row
    if (!waitForCondition([&setName] { return listedSetByName(setName) != nullptr; }, TestTimeout::mediumMs(), QStringLiteral("tile set listed"))) {
        QTest::qFail(qPrintable(QStringLiteral("Tile set not listed: %1").arg(setName)), __FILE__, __LINE__);
        return nullptr;
    }
    QQuickItem* const row = findVisibleItemScrolled(QStringLiteral("offlineMaps_setRow_") + setName, QStringLiteral("settingsPageFlickable"));
    if (!row) {
        QTest::qFail(qPrintable(QStringLiteral("Tile set has no row: %1").arg(setName)), __FILE__, __LINE__);
        return nullptr;
    }
    QQuickItem* const editButton = findItem(row, QStringLiteral("offlineMapInfo_editButton"));
    if (!editButton || !_clickItemAt(editButton, 0.5, 0.5, QStringLiteral("offlineMapInfo_editButton"))) {
        QTest::qFail("Edit button not clicked", __FILE__, __LINE__);
        return nullptr;
    }
    return offlineMapEditor();
}

QQuickItem* OfflineMapUITestBase::offlineMapEditor(int timeoutMs)
{
    QQuickItem* const editor = findVisibleItem(_rootItem, QStringLiteral("offlineMapEditor"), timeoutMs);
    if (!editor) {
        QTest::qFail("offline map editor did not open", __FILE__, __LINE__);
    }
    return editor;
}

GeoMapCamera* OfflineMapUITestBase::editorCamera(QQuickItem* editor)
{
    // Direct children only: the zoom previews are maps of their own, with cameras of the same name deeper down
    return editor ? editor->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"), Qt::FindDirectChildrenOnly) : nullptr;
}

bool OfflineMapUITestBase::zoomEditorMapTo(QQuickItem* editor, const QGeoCoordinate& center, double zoomLevel)
{
    GeoMapCamera* const cam = editorCamera(editor);
    if (!cam) {
        QTest::qFail("editor camera not found", __FILE__, __LINE__);
        return false;
    }
    cam->setCenter(center);
    cam->setDistance(cam->distanceForZoomLevel(zoomLevel));
    return true;
}

QString OfflineMapUITestBase::uniqueSetName(const QString& prefix)
{
    return prefix + QStringLiteral(" ") + QString::number(QDateTime::currentMSecsSinceEpoch() % 1000000);
}
