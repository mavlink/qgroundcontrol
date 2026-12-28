#include "FlyViewOccluderUITest.h"

#include <QtCore/QPointer>
#include <QtCore/QScopeGuard>
#include <QtPositioning/QGeoCoordinate>
#include <QtQuick/QQuickItem>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "Fact.h"
#include "GeoMapCamera.h"
#include "GeoScene.h"
#include "MapPositionTracker.h"
#include "MockLink.h"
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
                        const auto [mapItem, geoMap, cam] = flyViewGeoMap();
                        QVERIFY_NO_FAILURE();
                        auto* const scene = geoMap->findChild<GeoScene*>(QStringLiteral("geoMapScene"));
                        QVERIFY2(scene, "GeoScene not found");
                        auto* const positionTracker = geoMap->findChild<MapPositionTracker*>();
                        QVERIFY2(positionTracker, "MapPositionTracker not found");
                        const auto placeVehicleAt = [geoMap, cam, scene](const QPointF& screenPoint) {
                            const auto vehicleCoordinate = geoMap->property("_trackedVehicleCoordinate").value<QGeoCoordinate>();
                            cam->setCenter(scene->centerForCoordinateAtScreenPoint(vehicleCoordinate, screenPoint));
                        };

                        QQuickItem* const bottomRightRow = findVisibleItem(_rootItem, QStringLiteral("flyViewBottomRightRowLayout"), TestTimeout::longMs());
                        QVERIFY2(bottomRightRow, "Bottom right instrument row not visible");
                        QTRY_VERIFY_WITH_TIMEOUT(bottomRightRow->width() > 0 && bottomRightRow->height() > 0, TestTimeout::mediumMs());

                        // The one-shot centering on the first vehicle position would also move the map
                        QTRY_VERIFY_WITH_TIMEOUT(positionTracker->firstVehiclePositionReceived(), TestTimeout::longMs());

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
