#pragma once

#include <memory>

#include "Corrections/Support/CorrectionFixture.h"
#include "FlyViewSettings.h"
#include "GPSVehicleBindings.h"
#include "GeoMapCamera.h"
#include "GeoMapItem.h"
#include "GeoMapProjectedPath.h"
#include "GeoScene.h"
#include "SettingsManager.h"
#include "Support/GPSQmlTestHelpers.h"
#include "SurfacePatchModel.h"
#include "UnitsSettings.h"

namespace GPSTest {

/// The Fly View overlay with the application's active vehicle and a manually clocked correction source.
struct BaseStationMapFixture
{
    [[nodiscard]] bool open(bool enabled = true)
    {
        GPSVehicleBindings::bindActiveLink(&stream.corrections);
        showBase->setRawValue(enabled);
        SettingsManager::instance()->unitsSettings()->horizontalDistanceUnits()->setRawValue(UnitsSettings::HorizontalDistanceUnitsMeters);
        camera.setViewportSize(window.window()->size());
        camera.lookAt(QGeoCoordinate(32, 35), 0, 0, 8000000);
        scene.setCamera(&camera);
        surface.setScene(&scene);
        overlay = engine.create(
            QUrl(QStringLiteral("qrc:/qml/QGroundControl/FlyView/FlyViewBaseStation.qml")),
            {{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())},
             {QStringLiteral("scene"), QVariant::fromValue(&scene)},
             {QStringLiteral("surfaceModel"), QVariant::fromValue(&surface)},
             {QStringLiteral("isSatelliteMap"), false},
             {QStringLiteral("corrections"), QVariant::fromValue(&stream.corrections)}});
        if (!overlay || !window.show()) {
            return false;
        }
        pin = overlay->findChild<GeoMapItem*>(QStringLiteral("rtkBaseMarker"));
        path = overlay->findChild<GeoMapProjectedPath*>(QStringLiteral("rtkBaseLine"));
        line = overlay->findChild<QQuickItem*>(QStringLiteral("rtkBaseLineShape"));
        label = overlay->findChild<QQuickItem*>(QStringLiteral("rtkBaselineLabel"));
        return pin && path && line && label && publish(rtcmStation1005());
    }

    [[nodiscard]] bool publish(const QByteArray& frame)
    {
        stream.submit(frame);
        return advanceDiagnostics(stream.scheduler);
    }

    Fact* const showBase = SettingsManager::instance()->flyViewSettings()->showRtkBaseStation();
    CorrectionFixture stream;
    GeoMapCamera camera;
    GeoScene scene;
    SurfacePatchModel surface;
    QmlWindowFixture window{1000, 700};
    QmlEngine engine;
    std::unique_ptr<QObject> overlay;
    GeoMapItem* pin = nullptr;
    GeoMapProjectedPath* path = nullptr;
    QQuickItem* line = nullptr;
    QQuickItem* label = nullptr;
};

}  // namespace GPSTest
