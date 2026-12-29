#include "OfflineMapEditorUITest.h"

#include <cmath>
#include <memory>

#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QSettings>
#include <QtCore/QStringList>
#include <QtCore/QVariantList>
#include <QtPositioning/QGeoCoordinate>
#include <QtQml/QQmlComponent>
#include <QtQml/qqml.h>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

#include "Fact.h"
#include "FlightMapSettings.h"
#include "GeoMapCamera.h"
#include "OfflineMapsSettings.h"
#include "QGCCachedTileSet.h"
#include "QGCMapEngineManager.h"
#include "QGroundControlQmlGlobal.h"
#include "SettingsManager.h"
#include "UnitTestTileGenerator.h"

UT_REGISTER_TEST(OfflineMapEditorUITest)

void OfflineMapEditorUITest::_addNewSetOpensAtSharedViewWithoutSavingIt()
{
    // Seed a non-default shared map view, as the Fly View would have left it. The saved view is
    // reloaded from QSettings at engine boot, so both the settings and the in-memory copy are seeded.
    const QGeoCoordinate savedCenter(-33.8568, 151.2153);
    constexpr double kSavedZoom = 12.0;
    const QString settingsGroup = QStringLiteral("FlightMapPosition");
    const QStringList settingsKeys = {QStringLiteral("Latitude"), QStringLiteral("Longitude"), QStringLiteral("FlightMapZoom")};
    QVariantList previousValues;
    const QGeoCoordinate previousPosition = QGroundControlQmlGlobal::flightMapPosition();
    const double previousZoom = QGroundControlQmlGlobal::flightMapZoom();
    {
        QSettings settings;
        settings.beginGroup(settingsGroup);
        for (const QString& key : settingsKeys) {
            previousValues.append(settings.value(key));
        }
        settings.setValue(settingsKeys[0], savedCenter.latitude());
        settings.setValue(settingsKeys[1], savedCenter.longitude());
        settings.setValue(settingsKeys[2], kSavedZoom);
    }
    const auto savedViewGuard = qScopeGuard([&settingsGroup, &settingsKeys, &previousValues, previousPosition, previousZoom] {
        QGroundControlQmlGlobal::setFlightMapViewForTest(previousPosition, previousZoom);
        QSettings settings;
        settings.beginGroup(settingsGroup);
        for (qsizetype i = 0; i < settingsKeys.size(); i++) {
            if (previousValues[i].isValid()) {
                settings.setValue(settingsKeys[i], previousValues[i]);
            } else {
                settings.remove(settingsKeys[i]);
            }
        }
    });
    QGroundControlQmlGlobal::setFlightMapViewForTest(savedCenter, kSavedZoom);

    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QQuickItem* const editor = openAddNewSet();
    QVERIFY(editor);
    GeoMapCamera* const cam = editorCamera(editor);
    QVERIFY2(cam, "GeoMapCamera not found");

    // Opens exactly at the shared view
    QTRY_VERIFY2_WITH_TIMEOUT(
        cam->center().distanceTo(savedCenter) < 1.0,
        qPrintable(QStringLiteral("editor opened at %1, not the shared position %2").arg(cam->center().toString(), savedCenter.toString())), TestTimeout::mediumMs());
    QTRY_VERIFY2_WITH_TIMEOUT(
        std::abs(cam->zoomLevelForDistance(cam->distance()) - kSavedZoom) < 0.01,
        qPrintable(QStringLiteral("editor opened at zoom %1, not the shared zoom %2").arg(cam->zoomLevelForDistance(cam->distance())).arg(kSavedZoom)), TestTimeout::mediumMs());

    // Camera moves inside the editor must not be saved back to the shared view
    cam->setCenter(QGeoCoordinate(47.3769, 8.5417));
    cam->setDistance(cam->distanceForZoomLevel(5.0));
    QTRY_VERIFY2_WITH_TIMEOUT(cam->center().distanceTo(savedCenter) > 1000.0, "editor camera did not move", TestTimeout::mediumMs());
    QVERIFY2(QGroundControlQmlGlobal::flightMapPosition().distanceTo(savedCenter) < 1.0,
             qPrintable(QStringLiteral("editor camera move was saved to the shared position: %1").arg(QGroundControlQmlGlobal::flightMapPosition().toString())));
    QVERIFY2(std::abs(QGroundControlQmlGlobal::flightMapZoom() - kSavedZoom) < 0.01,
             qPrintable(QStringLiteral("editor camera zoom was saved to the shared zoom: %1").arg(QGroundControlQmlGlobal::flightMapZoom())));

    stopUI();
}

void OfflineMapEditorUITest::_addNewSetTileCountFollowsControls()
{
    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QQuickItem* const editor = openAddNewSet();
    QVERIFY(editor);
    QVERIFY(zoomEditorMapTo(editor, QGeoCoordinate(47.3847, 8.5473), 15.0));

    QGCMapEngineManager* const manager = QGCMapEngineManager::instance();
    QQuickItem* const minSlider = findItem(_rootItem, QStringLiteral("offlineMapEditor_minZoomSlider"));
    QQuickItem* const maxSlider = findItem(_rootItem, QStringLiteral("offlineMapEditor_maxZoomSlider"));
    QVERIFY(minSlider && maxSlider);
    QVERIFY(minSlider->setProperty("value", 10.0));
    QVERIFY(maxSlider->setProperty("value", 10.0));

    QTRY_VERIFY2_WITH_TIMEOUT(manager->tileCount() > 0, "the viewport never produced a tile count", TestTimeout::longMs());
    const quint64 countZoom10 = manager->tileCount();
    QVERIFY2(manager->tileSize() > 0, "estimated size is empty");

    // Widening the zoom range adds tiles
    QVERIFY(maxSlider->setProperty("value", 12.0));
    QTRY_VERIFY2_WITH_TIMEOUT(manager->tileCount() > countZoom10, "a wider zoom range did not raise the count", TestTimeout::mediumMs());
    const quint64 countZoom12 = manager->tileCount();

    // Elevation off: its tiles leave the count
    QVERIFY(clickButtonScrolled(QStringLiteral("offlineMapEditor_fetchElevation"), QStringLiteral("offlineMapEditor_flickable")));
    QTRY_VERIFY2_WITH_TIMEOUT(manager->tileCount() < countZoom12, "disabling elevation did not lower the count", TestTimeout::mediumMs());

    // The sliders end at the deepest zoom level of the map
    QVERIFY(editor->setProperty("mapType", QStringLiteral("Japan-GSI Relief")));
    QVERIFY(maxSlider->setProperty("value", 20.0));
    QCOMPARE(maxSlider->property("value").toInt(), QGCMapEngineManager::maximumZoom(QStringLiteral("Japan-GSI Relief")));

    // The min slider pushed past the max drags the max along
    QVERIFY(maxSlider->setProperty("value", 12.0));
    QVERIFY(minSlider->setProperty("value", 15.0));
    QTRY_COMPARE_WITH_TIMEOUT(maxSlider->property("value").toDouble(), 15.0, TestTimeout::mediumMs());

    stopUI();
}

void OfflineMapEditorUITest::_addNewSetOnlySavesZoomLevelsTheUserChose()
{
    const QString shallowMap = QStringLiteral("Japan-GSI Relief");
    const int shallowMaxZoom = QGCMapEngineManager::maximumZoom(shallowMap);
    OfflineMapsSettings* const settings = SettingsManager::instance()->offlineMapsSettings();
    Fact* const minZoom = settings->minZoomLevelDownload();
    Fact* const maxZoom = settings->maxZoomLevelDownload();
    maxZoom->setRawValue(shallowMaxZoom + 3);
    minZoom->setRawValue(shallowMaxZoom + 1);

    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QQuickItem* const editor = openAddNewSet();
    QVERIFY(editor);
    const QString deepMap = editor->property("mapType").toString();
    QQuickItem* const minSlider = findItem(_rootItem, QStringLiteral("offlineMapEditor_minZoomSlider"));
    QQuickItem* const maxSlider = findItem(_rootItem, QStringLiteral("offlineMapEditor_maxZoomSlider"));
    QVERIFY(minSlider && maxSlider);
    QCOMPARE(maxSlider->property("value").toInt(), shallowMaxZoom + 3);

    // A map that ends sooner limits the sliders, until another map is chosen
    QVERIFY(editor->setProperty("mapType", shallowMap));
    QCOMPARE(minSlider->property("value").toInt(), shallowMaxZoom);
    QCOMPARE(maxSlider->property("value").toInt(), shallowMaxZoom);
    QVERIFY(editor->setProperty("mapType", deepMap));
    QCOMPARE(minSlider->property("value").toInt(), shallowMaxZoom + 1);
    QCOMPARE(maxSlider->property("value").toInt(), shallowMaxZoom + 3);

    // The user drags the minimum on the map that ends sooner: the maximum was not chosen
    QVERIFY(editor->setProperty("mapType", shallowMap));
    QVERIFY(scrollIntoView(minSlider, QStringLiteral("offlineMapEditor_flickable")));
    const QQuickItem* const handle = minSlider->property("handle").value<QQuickItem*>();
    QVERIFY(handle);
    const QPoint from = sceneRect(handle).center().toPoint();
    dragMouse(from, from - QPoint(qRound(minSlider->width() / 2), 0));
    QCOMPARE_LT(minSlider->property("value").toInt(), shallowMaxZoom);
    QCOMPARE(minZoom->rawValue().toInt(), minSlider->property("value").toInt());
    QCOMPARE(maxZoom->rawValue().toInt(), shallowMaxZoom + 3);

    stopUI();
}

void OfflineMapEditorUITest::_addNewSetIsOfAMapThatCanBeDownloaded()
{
    // The user looks at the map of imported tiles, which has none to download
    FlightMapSettings* const flightMapSettings = SettingsManager::instance()->flightMapSettings();
    flightMapSettings->mapProvider()->setRawValue(QStringLiteral("MBTiles"));
    flightMapSettings->mapType()->setRawValue(QStringLiteral("Imported"));

    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QQuickItem* const editor = openAddNewSet();
    QVERIFY(editor);
    QQuickItem* const mapCombo = findItem(_rootItem, QStringLiteral("offlineMapEditor_mapTypeCombo"));
    QVERIFY(mapCombo);
    const QString firstMap = QGCMapEngineManager::mapList().constFirst();
    QCOMPARE(mapCombo->property("currentText").toString(), firstMap);
    QCOMPARE(editor->property("mapType").toString(), firstMap);

    stopUI();
}

void OfflineMapEditorUITest::_addNewSetTooManyTilesBlocksDownload()
{
    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QQuickItem* const tooManyEditor = openAddNewSet();
    QVERIFY(tooManyEditor);
    QVERIFY(zoomEditorMapTo(tooManyEditor, QGeoCoordinate(47.3847, 8.5473), 15.0));

    QQuickItem* const maxSlider = findItem(_rootItem, QStringLiteral("offlineMapEditor_maxZoomSlider"));
    QVERIFY(maxSlider);
    QVERIFY(maxSlider->setProperty("value", 16.0));
    const QGCMapEngineManager* const manager = QGCMapEngineManager::instance();
    QTRY_VERIFY2_WITH_TIMEOUT((manager->imageTileCount() > 1) && (manager->elevationTileCount() > 1), "the viewport never produced a tile count", TestTimeout::longMs());

    // Both at their limit, which their sum exceeds
    OfflineMapsSettings* const settings = SettingsManager::instance()->offlineMapsSettings();
    const uint imageTiles = static_cast<uint>(manager->imageTileCount());
    const uint elevationTiles = static_cast<uint>(manager->elevationTileCount());
    settings->maxTilesForDownload()->setRawValue(imageTiles);
    settings->maxElevationTilesForDownload()->setRawValue(elevationTiles);
    const auto verifyLimits = [this](bool tooManyImage, bool tooManyElevation, const QString& context) {
        return verifyVisibility(QStringLiteral("offlineMapEditor_tooManyTiles"), tooManyImage, context) &&
            verifyVisibility(QStringLiteral("offlineMapEditor_tooManyElevationTiles"), tooManyElevation, context) &&
            verifyEnabled(QStringLiteral("offlineMapEditor_downloadButton"), !tooManyImage && !tooManyElevation, context);
    };
    QVERIFY(verifyLimits(false, false, QStringLiteral("at both limits")));

    settings->maxTilesForDownload()->setRawValue(imageTiles - 1);
    QVERIFY(verifyLimits(true, false, QStringLiteral("over the limit of map tiles")));

    settings->maxTilesForDownload()->setRawValue(imageTiles);
    settings->maxElevationTilesForDownload()->setRawValue(elevationTiles - 1);
    QVERIFY(verifyLimits(false, true, QStringLiteral("over the limit of elevation tiles")));

    // Without elevation its limit does not matter
    QVERIFY(clickButtonScrolled(QStringLiteral("offlineMapEditor_fetchElevation"), QStringLiteral("offlineMapEditor_flickable")));
    QVERIFY(verifyLimits(false, false, QStringLiteral("without elevation")));

    stopUI();
}

void OfflineMapEditorUITest::_addNewSetDuplicateNameRejected()
{
    SeededTileSet spec;
    spec.name = uniqueSetName(QStringLiteral("UITest Dupe"));
    QVERIFY(seedTileSet(spec));

    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QQuickItem* const dupeEditor = openAddNewSet();
    QVERIFY(dupeEditor);
    QVERIFY(zoomEditorMapTo(dupeEditor, QGeoCoordinate(47.3847, 8.5473), 15.0));
    // The name field resets itself to a unique name while the tile sets load: type only once that settled
    QVERIFY(UnitTestTileGenerator::waitForTileCache());
    QTRY_VERIFY2_WITH_TIMEOUT(listedSetByName(spec.name) != nullptr, "seeded set never listed", TestTimeout::mediumMs());

    QQuickItem* const nameField = findItem(_rootItem, QStringLiteral("offlineMapEditor_setName"));
    QVERIFY(nameField);
    QVERIFY(nameField->setProperty("text", spec.name));
    QTRY_VERIFY2_WITH_TIMEOUT(QGCMapEngineManager::instance()->tileCount() > 0, "the viewport never produced a tile count", TestTimeout::longMs());
    QVERIFY(verifyEnabled(QStringLiteral("offlineMapEditor_downloadButton"), true, QStringLiteral("small area")));

    QVERIFY(clickButtonScrolled(QStringLiteral("offlineMapEditor_downloadButton"), QStringLiteral("offlineMapEditor_flickable")));
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_duplicateName"), true, QStringLiteral("duplicate name")));
    QVERIFY2(findItem(_rootItem, QStringLiteral("offlineMapEditor")), "editor closed despite the duplicate name");

    stopUI();
}

void OfflineMapEditorUITest::_addNewSetDownloadCreatesCompleteSet()
{
    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QQuickItem* const editor = openAddNewSet();
    QVERIFY(editor);
    QVERIFY(zoomEditorMapTo(editor, QGeoCoordinate(47.3847, 8.5473), 15.0));

    QGCMapEngineManager* const manager = QGCMapEngineManager::instance();
    _cannedTileServer.body = UnitTestTileGenerator::syntheticImageTileData();
    manager->setTileSetNetworkManagerForTest(&_cannedTileServer);

    // Imagery only: an elevation download gates on the terrain data monitor
    QVERIFY(clickButtonScrolled(QStringLiteral("offlineMapEditor_fetchElevation"), QStringLiteral("offlineMapEditor_flickable")));
    QQuickItem* const minSlider = findItem(_rootItem, QStringLiteral("offlineMapEditor_minZoomSlider"));
    QQuickItem* const maxSlider = findItem(_rootItem, QStringLiteral("offlineMapEditor_maxZoomSlider"));
    QVERIFY(minSlider && maxSlider);
    QVERIFY(minSlider->setProperty("value", 10.0));
    QVERIFY(maxSlider->setProperty("value", 10.0));
    // The name field resets itself to a unique name while the tile sets load: type only once that settled
    QVERIFY(UnitTestTileGenerator::waitForTileCache());
    const QString setName = uniqueSetName(QStringLiteral("UITest Download"));
    QQuickItem* const nameField = findItem(_rootItem, QStringLiteral("offlineMapEditor_setName"));
    QVERIFY(nameField);
    QVERIFY(nameField->setProperty("text", setName));

    QTRY_VERIFY2_WITH_TIMEOUT(manager->tileCount() > 0, "the viewport never produced a tile count", TestTimeout::longMs());
    QVERIFY(verifyEnabled(QStringLiteral("offlineMapEditor_downloadButton"), true, QStringLiteral("small area")));
    QVERIFY(clickButtonScrolled(QStringLiteral("offlineMapEditor_downloadButton"), QStringLiteral("offlineMapEditor_flickable")));

    // The editor closes, the set is listed, and the canned downloads complete it
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor"), false, QStringLiteral("editor closed")));
    QGCCachedTileSet* created = nullptr;
    QTRY_VERIFY2_WITH_TIMEOUT((created = listedSetByName(setName)) != nullptr, "new set never listed", TestTimeout::mediumMs());
    trackSetForCleanup(created->id());
    QTRY_VERIFY2_WITH_TIMEOUT(
        created->complete(), qPrintable(QStringLiteral("download never completed: %1 of %2 tiles").arg(created->savedTileCount()).arg(created->totalTileCount())),
        TestTimeout::longMs());
    QVERIFY(findVisibleItemScrolled(QStringLiteral("offlineMaps_setRow_") + setName, QStringLiteral("settingsPageFlickable")));
    // The unchecked elevation checkbox suppressed the companion elevation set
    QVERIFY2(!listedSetByName(setName + QStringLiteral(" Elevation")), "elevation set was created despite the unchecked checkbox");

    stopUI();
}

void OfflineMapEditorUITest::_editorMapNorthLockedPanZoomOnly()
{
    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QQuickItem* const editor = openAddNewSet();
    QVERIFY(editor);
    GeoMapCamera* const cam = editorCamera(editor);
    QVERIFY(cam);
    QTRY_VERIFY_WITH_TIMEOUT(cam->center().isValid(), TestTimeout::mediumMs());

    const QPoint center(static_cast<int>(_rootItem->width() / 2), static_cast<int>(_rootItem->height() / 2));
    const QPoint target = center + QPoint(80, 50);
    const QGeoCoordinate centerBefore = cam->center();

    // Orbit and look gestures are locked out: the camera stays north-up top-down
    dragMouse(center, target, Qt::RightButton);
    QCOMPARE(cam->heading(), 0.0);
    QCOMPARE(cam->tilt(), 0.0);
    dragMouse(center, target, Qt::LeftButton, Qt::ShiftModifier);
    QCOMPARE(cam->heading(), 0.0);
    QCOMPARE(cam->tilt(), 0.0);
    QVERIFY2(cam->center().distanceTo(centerBefore) < 1.0, "a locked-out gesture moved the camera");

    // Pan and wheel zoom still work
    dragMouse(center, target);
    QTRY_VERIFY2_WITH_TIMEOUT(cam->center().distanceTo(centerBefore) > 10.0, "left-drag did not pan", TestTimeout::mediumMs());
    const double distanceBefore = cam->distance();
    QTest::wheelEvent(_window, center, QPoint(0, 120));
    QTRY_VERIFY2_WITH_TIMEOUT(cam->distance() < distanceBefore, "wheel did not zoom", TestTimeout::mediumMs());
    QCOMPARE(cam->heading(), 0.0);
    QCOMPARE(cam->tilt(), 0.0);

    stopUI();
}

void OfflineMapEditorUITest::_editorMapScaleBecomesValid()
{
    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QVERIFY(openAddNewSet());

    QQuickItem* const scale = findVisibleItem(_rootItem, QStringLiteral("offlineMapEditor_mapScale"));
    QVERIFY2(scale, "map scale not shown");
    QQuickItem* const scaleText = findItem(scale, QStringLiteral("scaleText"));
    QVERIFY(scaleText);
    // The scale resolves against rendered terrain, which streams in after the editor opens. A real
    // distance is required, not just a change: the scale starts at a placeholder.
    const QRegularExpression scalePattern(QStringLiteral("^[1-9]\\d*(\\.\\d+)? (m|km|ft|miles?)$"));
    QTRY_VERIFY2_WITH_TIMEOUT(scalePattern.match(scaleText->property("text").toString()).hasMatch(),
                              qPrintable(QStringLiteral("scale never showed a distance: \"%1\"").arg(scaleText->property("text").toString())), TestTimeout::longMs());

    stopUI();
}

void OfflineMapEditorUITest::_zoomPreviewsTrackMainMapAndHide()
{
    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QQuickItem* const editor = openAddNewSet();
    QVERIFY(editor);
    GeoMapCamera* const mainCam = editorCamera(editor);
    QVERIFY(mainCam);

    QQuickItem* const minPreview = findVisibleItem(_rootItem, QStringLiteral("offlineMapEditor_minZoomPreview"));
    QQuickItem* const maxPreview = findVisibleItem(_rootItem, QStringLiteral("offlineMapEditor_maxZoomPreview"));
    QVERIFY(minPreview && maxPreview);
    GeoMapCamera* const minCam = minPreview->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"), Qt::FindDirectChildrenOnly);
    QVERIFY(minCam);

    // Pinned to the main map's center at the slider's fixed zoom
    QTRY_VERIFY_WITH_TIMEOUT(minCam->center().distanceTo(mainCam->center()) < 1.0, TestTimeout::mediumMs());
    const double minZoomValue = findItem(_rootItem, QStringLiteral("offlineMapEditor_minZoomSlider"))->property("value").toDouble();
    QTRY_VERIFY2_WITH_TIMEOUT(
        std::abs(minCam->zoomLevelForDistance(minCam->distance()) - minZoomValue) < 0.05,
        qPrintable(QStringLiteral("preview zoom %1 is not the slider's %2").arg(minCam->zoomLevelForDistance(minCam->distance())).arg(minZoomValue)), TestTimeout::mediumMs());

    // Panning the main map moves the previews with it
    const QGeoCoordinate moved(mainCam->center().latitude() + 0.02, mainCam->center().longitude());
    mainCam->setCenter(moved);
    QTRY_VERIFY_WITH_TIMEOUT(minCam->center().distanceTo(moved) < 1.0, TestTimeout::mediumMs());

    // The map's pan handler cannot steal a drag off the preview, nor the wheel zoom it: the camera
    // stays pinned. The drag's press-release pair counts as the hide click, hiding both previews.
    const QPointF previewCenter = minPreview->mapToScene(QPointF(minPreview->width() / 2, minPreview->height() / 2));
    const double pinnedDistance = minCam->distance();
    QTest::wheelEvent(_window, previewCenter.toPoint(), QPoint(0, 120));
    QVERIFY2(std::abs(minCam->distance() - pinnedDistance) < 1.0, "a wheel zoomed the pinned preview camera");
    dragMouse(previewCenter.toPoint(), previewCenter.toPoint() + QPoint(40, 25));
    QVERIFY2(minCam->center().distanceTo(moved) < 1.0, "a drag moved the pinned preview camera");
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_minZoomPreview"), false, QStringLiteral("preview dragged")));
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_maxZoomPreview"), false, QStringLiteral("preview dragged")));

    // A hidden preview is left alone while the main map moves
    const QGeoCoordinate hiddenCenter = minCam->center();
    const QGeoCoordinate movedAgain(moved.latitude() + 0.02, moved.longitude());
    mainCam->setCenter(movedAgain);
    QTRY_VERIFY_WITH_TIMEOUT(mainCam->center().distanceTo(movedAgain) < 1.0, TestTimeout::mediumMs());
    QVERIFY2(minCam->center().distanceTo(hiddenCenter) < 1.0, "hidden preview was synced");

    // The Show button brings them back, snapped to wherever the main map moved meanwhile
    QVERIFY(clickButton(QStringLiteral("offlineMapEditor_showPreviewsButton")));
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_minZoomPreview"), true, QStringLiteral("previews shown")));
    QVERIFY(verifyVisibility(QStringLiteral("offlineMapEditor_maxZoomPreview"), true, QStringLiteral("previews shown")));
    QTRY_VERIFY_WITH_TIMEOUT(minCam->center().distanceTo(movedAgain) < 1.0, TestTimeout::mediumMs());

    stopUI();
}

void OfflineMapEditorUITest::_mapBlocksPointerEventsFromItemsBehind()
{
    QVERIFY_NO_FAILURE(startUI());
    QVERIFY(openSettingsPage(QStringLiteral("Maps")));
    QQuickItem* const editor = openAddNewSet();
    QVERIFY(editor);
    GeoMapCamera* const cam = editorCamera(editor);
    QVERIFY(cam);
    QTRY_VERIFY_WITH_TIMEOUT(cam->center().isValid(), TestTimeout::mediumMs());

    // An instrumented MouseArea stacked behind the full-screen map, where the settings page sits.
    // Without the map's pointer-event floor the gesture handlers leave presses, hovers and wheel
    // unaccepted, and they fall through to it (PR 15556 review).
    QQmlComponent component(qmlEngine(editor));
    component.setData(
        "import QtQuick\n"
        "MouseArea {\n"
        "    hoverEnabled: true\n"
        "    acceptedButtons: Qt.AllButtons\n"
        "    cursorShape: Qt.IBeamCursor\n"
        "    property int pressCount: 0\n"
        "    property int wheelCount: 0\n"
        "    onPressed: (mouse) => pressCount++\n"
        "    onWheel: (wheel) => wheelCount++\n"
        "}\n",
        QUrl());
    QTRY_VERIFY2_WITH_TIMEOUT(!component.isLoading(), qPrintable(component.errorString()), TestTimeout::mediumMs());
    const std::unique_ptr<QQuickItem> probe(qobject_cast<QQuickItem*>(component.create(qmlContext(editor))));
    QVERIFY2(probe, qPrintable(component.errorString()));
    probe->setParentItem(editor->parentItem());
    probe->setPosition(editor->position());
    probe->setSize(editor->size());
    probe->stackBefore(editor);

    const QPoint overMap(static_cast<int>(_rootItem->width() / 2), static_cast<int>(_rootItem->height() / 2));
    QTest::mouseMove(_window, overMap);
    QVERIFY2(!probe->property("containsMouse").toBool(), "hover reached the item behind the map");
    QVERIFY2(_window->cursor().shape() != Qt::IBeamCursor, "the item behind the map set the cursor through it");

    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, overMap);
    QCOMPARE(probe->property("pressCount").toInt(), 0);

    const double distanceBefore = cam->distance();
    QTest::wheelEvent(_window, overMap, QPoint(0, 120));
    QTRY_VERIFY2_WITH_TIMEOUT(cam->distance() < distanceBefore, "wheel did not zoom over the probe", TestTimeout::mediumMs());
    QCOMPARE(probe->property("wheelCount").toInt(), 0);

    // The floor must not hold the grab either: a drag still steals and pans
    const QGeoCoordinate centerBefore = cam->center();
    dragMouse(overMap, overMap + QPoint(80, 50));
    QTRY_VERIFY2_WITH_TIMEOUT(cam->center().distanceTo(centerBefore) > 10.0, "left-drag did not pan over the probe", TestTimeout::mediumMs());
    QCOMPARE(probe->property("pressCount").toInt(), 0);

    stopUI();
}
