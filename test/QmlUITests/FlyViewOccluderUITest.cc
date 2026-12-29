#include "FlyViewOccluderUITest.h"

#include <QtCore/QPointer>
#include <QtCore/QScopeGuard>
#include <QtPositioning/QGeoCoordinate>
#include <QtQuick/QQuickItem>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "Fact.h"
#include "Fixtures/CannedNetwork.h"
#include "FlightMapSettings.h"
#include "GeoMapCamera.h"
#include "GeoScene.h"
#include "MBTilesTestFile.h"
#include "MapPositionTracker.h"
#include "MapSuppliers.h"
#include "MockLink.h"
#include "QGCCachedTileSet.h"
#include "QGCMapEngineManager.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "Vehicle.h"
#include "VideoSettings.h"

UT_REGISTER_TEST(FlyViewOccluderUITest)

// Map following treats the Fly View widgets as occluders: a vehicle hidden under
// the bottom right instrument row recenters the map, a vehicle in the clear does not
void FlyViewOccluderUITest::_testVehicleUnderWidgetRecenters()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [this](QPointer<MockLink>, Vehicle*) {
                        const auto [mapItem, geoMap, cam] = flyView().geoMap();
                        QVERIFY_NO_FAILURE();
                        auto* const scene = geoMap->findChild<GeoScene*>(QStringLiteral("geoMapScene"));
                        QVERIFY2(scene, "GeoScene not found");
                        const auto placeVehicleAt = [geoMap, cam, scene](const QPointF& screenPoint) {
                            const auto vehicleCoordinate = geoMap->property("_trackedVehicleCoordinate").value<QGeoCoordinate>();
                            cam->setCenter(scene->centerForCoordinateAtScreenPoint(vehicleCoordinate, screenPoint));
                        };

                        QQuickItem* const bottomRightRow = findVisibleItem(_rootItem, QStringLiteral("flyViewBottomRightRowLayout"), TestTimeout::longMs());
                        QVERIFY2(bottomRightRow, "Bottom right instrument row not visible");
                        QTRY_VERIFY_WITH_TIMEOUT(bottomRightRow->width() > 0 && bottomRightRow->height() > 0, TestTimeout::mediumMs());

                        auto* const positionTracker = waitForMapVehiclePosition(geoMap);
                        QVERIFY(positionTracker);
                        QSignalSpy recenterSpy(positionTracker, &MapPositionTracker::recenterVehicleTo);
                        placeVehicleAt(QPointF(mapItem->width() / 2, mapItem->height() / 2));
                        QVERIFY_NO_SIGNAL_WAIT(recenterSpy, TestTimeout::shortMs());

                        placeVehicleAt(mapItem->mapFromItem(bottomRightRow, QPointF(bottomRightRow->width() / 2, bottomRightRow->height() / 2)));
                        QTRY_VERIFY_WITH_TIMEOUT(recenterSpy.count() > 0, TestTimeout::mediumMs());
                    });
}

// The hidden tiles only cover the map with the button that shows them, so only that is an occluder
void FlyViewOccluderUITest::_testHiddenTilesOccludeShowButtonOnly()
{
    // A configured video stream is what makes the Fly View show tiles
    Fact* const videoSource = SettingsManager::instance()->videoSettings()->videoSource();
    videoSource->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));

    QVERIFY_NO_FAILURE(startUI());

    const QPointer<QQuickItem> tiles = findVisibleItem(_rootItem, QStringLiteral("flyViewTiles"), TestTimeout::longMs());
    QVERIFY2(tiles, "Tiles not visible");
    QQuickItem* const widgetLayer = findVisibleItem(_rootItem, QStringLiteral("flyViewWidgetLayer"));
    QVERIFY2(widgetLayer, "Fly View widget layer not visible");
    QObject* const occluders = widgetLayer->property("occluders").value<QObject*>();
    QVERIFY2(occluders, "Widget layer occluders not found");

    // The choice is saved: restore it even if an assertion bails out early
    const auto expandGuard = qScopeGuard([tiles] {
        if (tiles) {
            QMetaObject::invokeMethod(tiles, "setExpanded", Q_ARG(QVariant, true));
        }
    });
    const auto occluder = [occluders, widgetLayer] { return widgetLayer->mapRectToScene(occluders->property("tileStrip").toRectF()); };

    QCOMPARE(occluder(), sceneRect(tiles));
    const qreal tileHeight = tiles->height();

    // The hide button only shows on hover
    QVERIFY(QMetaObject::invokeMethod(tiles, "setExpanded", Q_ARG(QVariant, false)));
    QQuickItem* const showButton = findVisibleItem(_rootItem, QStringLiteral("flyViewTilesShowButton"));
    QVERIFY(showButton);
    QCOMPARE_LT(showButton->height(), tileHeight);
    QCOMPARE(occluder(), sceneRect(showButton));

    QVERIFY(clickButton(QStringLiteral("flyViewTilesShowButton")));
    QTRY_COMPARE(tiles->height(), tileHeight);
    QCOMPARE(occluder(), sceneRect(tiles));

    stopUI();
}

// The credit of the map is in the corner of the tool strip and the tile strip, which must not cover it
void FlyViewOccluderUITest::_testMapCreditIsClearOfTheWidgets()
{
    FlightMapSettings* const mapSettings = SettingsManager::instance()->flightMapSettings();
    mapSettings->mapProvider()->setRawValue(QStringLiteral("Bing"));
    mapSettings->mapType()->setRawValue(QStringLiteral("Hybrid"));
    SettingsManager::instance()->videoSettings()->videoSource()->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));

    QVERIFY_NO_FAILURE(startUI());
    const auto [mapItem, geoMap, cam] = flyView().geoMap();
    QVERIFY_NO_FAILURE();

    const QQuickItem* const credit = findVisibleItem(_rootItem, QStringLiteral("mapAttribution"), TestTimeout::mediumMs());
    QVERIFY2(credit, "the map shows no credit");
    const auto creditText = [credit] { return credit->property("text").toString(); };
    QCOMPARE(creditText(), QGCMapEngineManager::mapAttribution(QStringLiteral("Bing Hybrid")));

    const QQuickItem* const toolStrip = findVisibleItem(_rootItem, QStringLiteral("flyViewToolStrip"));
    QVERIFY2(toolStrip, "tool strip not visible");
    const QQuickItem* const tiles = findVisibleItem(_rootItem, QStringLiteral("flyViewTiles"), TestTimeout::longMs());
    QVERIFY2(tiles, "Tiles not visible");
    QTRY_VERIFY_WITH_TIMEOUT(!sceneRect(credit).intersects(sceneRect(tiles)), TestTimeout::mediumMs());
    QVERIFY(!sceneRect(credit).intersects(sceneRect(toolStrip)));
    QVERIFY(sceneRect(mapItem).contains(sceneRect(credit)));

    // 3D draws the relief, whose source is then credited as well
    const QString imageryCredit = creditText();
    cam->setMode(GeoMapCamera::Mode::Mode3D);
    QTRY_COMPARE_WITH_TIMEOUT(creditText(), imageryCredit + QStringLiteral(" | ") + QGCMapEngineManager::terrainAttribution(), TestTimeout::mediumMs());
    cam->setMode(GeoMapCamera::Mode::Mode2D);

    // Esri publishes who supplied the data of which area
    CannedNetworkAccessManager server;
    server.body = QByteArrayLiteral(R"({"contributors":[{"attribution":"A","coverageAreas":[{"zoomMax":23,"zoomMin":0,"score":1,"bbox":[-90,-180,90,180]}]}]})");
    MapSuppliers* const suppliers = QGCMapEngineManager::instance()->mapSuppliers();
    suppliers->setNetworkManager(&server);
    const auto disconnectSuppliers = qScopeGuard([suppliers] { suppliers->setNetworkManager(nullptr); });
    mapSettings->mapProvider()->setRawValue(QStringLiteral("Esri"));
    mapSettings->mapType()->setRawValue(QStringLiteral("World Satellite"));
    QTRY_COMPARE_WITH_TIMEOUT(creditText(), QStringLiteral("Powered by Esri | A"), TestTimeout::mediumMs());

    // No one is known to credit for the source that the user sets
    mapSettings->mapProvider()->setRawValue(QStringLiteral("CustomURL"));
    mapSettings->mapType()->setRawValue(QStringLiteral("Custom"));
    QTRY_VERIFY_WITH_TIMEOUT(!credit->isVisible(), TestTimeout::mediumMs());

    // An imported file can name whom to credit. The credit comes and goes with the file
    mapSettings->mapProvider()->setRawValue(QStringLiteral("MBTiles"));
    mapSettings->mapType()->setRawValue(QStringLiteral("Imported"));
    const QString setName = QStringLiteral("UITest Credit");
    const QString path = tempFilePath(setName + QStringLiteral(".mbtiles"));
    QVERIFY(MBTilesTestFile::create(path, QStringLiteral("('attribution', '&copy; A')"), QStringLiteral("(3, 4, 5, x'%1')").arg(MBTilesTestFile::imageHex())));
    QGCMapEngineManager* const manager = QGCMapEngineManager::instance();
    QVERIFY(manager->importSets(path));
    QTRY_VERIFY_WITH_TIMEOUT(credit->isVisible(), TestTimeout::mediumMs());
    QCOMPARE(creditText(), QStringLiteral("© A"));
    QTRY_VERIFY_WITH_TIMEOUT(manager->findName(setName), TestTimeout::mediumMs());
    for (int i = 0; i < manager->tileSets()->count(); i++) {
        QGCCachedTileSet* const tileSet = qobject_cast<QGCCachedTileSet*>(manager->tileSets()->get(i));
        if (tileSet && (tileSet->name() == setName)) {
            manager->deleteTileSet(tileSet);
            break;
        }
    }
    QTRY_VERIFY_WITH_TIMEOUT(!credit->isVisible(), TestTimeout::mediumMs());
    manager->resetAction();

    stopUI();
}
