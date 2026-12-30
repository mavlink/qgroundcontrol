#include "FlyViewItems.h"

#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

#include "GeoMapCamera.h"

namespace {

QList<QQuickItem*> visibleJoystickPads(QQuickItem* root)
{
    if (!root || !root->isVisible()) {
        return {};
    }
    if (root->property("touchActive").isValid()) {
        return {root};
    }
    QList<QQuickItem*> pads;
    const QList<QQuickItem*> children = root->childItems();
    for (QQuickItem* const child : children) {
        pads.append(visibleJoystickPads(child));
    }
    return pads;
}

}  // namespace

FlyViewItems::GeoMap FlyViewItems::geoMap() const
{
    GeoMap geoMap;
    geoMap.viewport = visibleItem(QStringLiteral("geoMapViewport"), TestTimeout::longMs());
    if (geoMap.viewport) {
        geoMap.map = geoMap.viewport->parentItem();
        geoMap.camera = geoMap.map->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
    }
    if (!geoMap.camera) {
        QTest::qFail(geoMap.viewport ? "Fly view has no GeoMapCamera" : "Fly view GeoMap viewport not visible", __FILE__, __LINE__);
    }
    return geoMap;
}

void FlyViewItems::showMap() const
{
    _show(QStringLiteral("flyViewMapTile"), true);
}

void FlyViewItems::showVideo() const
{
    _show(QStringLiteral("flyViewVideoTile"), false);
}

void FlyViewItems::_show(const QString& tileName, bool mapIsMain) const
{
    const QPointer<QQuickItem> tiles = findItem(scopeItem(), QStringLiteral("flyViewTiles"));
    QVERIFY(tiles);
    QVERIFY(clickButton(tileName));
    QTRY_VERIFY_WITH_TIMEOUT(tiles && (tiles->property("mapIsMain").toBool() == mapIsMain), TestTimeout::mediumMs());
}

QList<QQuickItem*> FlyViewItems::joystickPads() const
{
    return visibleJoystickPads(scopeItem());
}
