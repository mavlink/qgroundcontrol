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

UT_REGISTER_TEST(FlyViewOccluderUITest, TestLabel::Integration)

namespace {

// Generous ceilings: first appearance of loader/engine-gated items vs. QTRY settle polling
constexpr int kItemAppearTimeoutMs = 10000;
constexpr int kSettleTimeoutMs = 5000;

}  // namespace

// Map following treats the Fly View widgets as occluders: a vehicle hidden under
// the bottom right instrument row recenters the map, a vehicle in the clear does not
void FlyViewOccluderUITest::_testVehicleUnderWidgetRecenters()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [this](QPointer<MockLink>, Vehicle*) {
                        QQuickItem* const mapItem = findVisibleItem(_rootItem, QStringLiteral("geoMapViewport"), kItemAppearTimeoutMs);
                        QVERIFY2(mapItem, "GeoMap 3D viewport not visible");
                        QQuickItem* const geoMap = mapItem->parentItem();
                        auto* const cam = geoMap->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
                        QVERIFY2(cam, "GeoMapCamera not found");
                        auto* const scene = geoMap->findChild<GeoScene*>(QStringLiteral("geoMapScene"));
                        QVERIFY2(scene, "GeoScene not found");
                        auto* const positionTracker = geoMap->findChild<MapPositionTracker*>();
                        QVERIFY2(positionTracker, "MapPositionTracker not found");
                        const auto placeVehicleAt = [geoMap, cam, scene](const QPointF& screenPoint) {
                            const auto vehicleCoordinate = geoMap->property("_trackedVehicleCoordinate").value<QGeoCoordinate>();
                            cam->setCenter(scene->centerForCoordinateAtScreenPoint(vehicleCoordinate, screenPoint));
                        };

                        QQuickItem* const bottomRightRow = findVisibleItem(_rootItem, QStringLiteral("flyViewBottomRightRowLayout"), kItemAppearTimeoutMs);
                        QVERIFY2(bottomRightRow, "Bottom right instrument row not visible");
                        QTRY_VERIFY_WITH_TIMEOUT(bottomRightRow->width() > 0 && bottomRightRow->height() > 0, kSettleTimeoutMs);

                        // The one-shot centering on the first vehicle position would also move the map
                        QTRY_VERIFY_WITH_TIMEOUT(positionTracker->firstVehiclePositionReceived(), kItemAppearTimeoutMs);

                        QSignalSpy recenterSpy(positionTracker, &MapPositionTracker::recenterVehicleTo);
                        placeVehicleAt(QPointF(mapItem->width() / 2, mapItem->height() / 2));
                        QVERIFY_NO_SIGNAL_WAIT(recenterSpy, TestTimeout::shortMs());

                        placeVehicleAt(mapItem->mapFromItem(bottomRightRow, QPointF(bottomRightRow->width() / 2, bottomRightRow->height() / 2)));
                        QTRY_VERIFY_WITH_TIMEOUT(recenterSpy.count() > 0, kSettleTimeoutMs);
                    });
}

// A collapsed PiP only covers the map with its restore button, so only that is an occluder
void FlyViewOccluderUITest::_testCollapsedPipOccludesRestoreButtonOnly()
{
    // A configured video stream is what makes the Fly View offer PiP
    Fact* const videoSource = SettingsManager::instance()->videoSettings()->videoSource();
    const QVariant savedVideoSource = videoSource->rawValue();
    const auto videoGuard = qScopeGuard([videoSource, savedVideoSource] { videoSource->setRawValue(savedVideoSource); });
    videoSource->setRawValue(QString::fromLatin1(VideoSettings::videoSourceUDPH264));

    startUI();
    if (QTest::currentTestFailed()) {
        return;
    }

    const QPointer<QQuickItem> pipView = findVisibleItem(_rootItem, QStringLiteral("flyViewPipView"), kItemAppearTimeoutMs);
    QVERIFY2(pipView, "PiP view not visible");
    QQuickItem* const widgetLayer = findVisibleItem(_rootItem, QStringLiteral("flyViewWidgetLayer"));
    QVERIFY2(widgetLayer, "Fly View widget layer not visible");
    QObject* const occluders = widgetLayer->property("occluders").value<QObject*>();
    QVERIFY2(occluders, "Widget layer occluders not found");

    // The collapsed state is persisted: restore it even if an assertion bails out early
    const auto expandGuard = qScopeGuard([pipView] {
        if (pipView) {
            QMetaObject::invokeMethod(pipView, "_setPipIsExpanded", Q_ARG(QVariant, true));
        }
    });
    const auto pipOccluderSize = [occluders] { return occluders->property("pipView").toRectF().size(); };
    const auto pipOccupiedSize = [pipView] { return pipView->property("occupiedRect").toRectF().size(); };

    QCOMPARE(pipOccupiedSize(), pipView->size());
    QCOMPARE(pipOccluderSize(), pipView->size());

    // The hide button only shows on hover
    QVERIFY(QMetaObject::invokeMethod(pipView, "_setPipIsExpanded", Q_ARG(QVariant, false)));
    QCOMPARE_LT(pipOccupiedSize().height(), pipView->height() / 2);
    QCOMPARE(pipOccluderSize(), pipOccupiedSize());

    QVERIFY(QMetaObject::invokeMethod(pipView, "_setPipIsExpanded", Q_ARG(QVariant, true)));
    QCOMPARE(pipOccluderSize(), pipView->size());

    stopUI();
}
