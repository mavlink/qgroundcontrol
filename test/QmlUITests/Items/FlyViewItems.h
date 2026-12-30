#pragma once

#include <QtCore/QList>

#include "QmlItems.h"

class GeoMapCamera;

/// The Fly View of a running UI
class FlyViewItems : public QmlItems
{
public:
    using QmlItems::QmlItems;

    struct GeoMap
    {
        QQuickItem* viewport = nullptr;
        QQuickItem* map = nullptr;
        GeoMapCamera* camera = nullptr;
    };

    /// The GeoMap once it shows. Fails the test if it doesn't: call QVERIFY_NO_FAILURE().
    GeoMap geoMap() const;

    /// Gives the main view to the map or to the video, which must be configured, with a click on its tile.
    void showMap() const;
    void showVideo() const;

    /// The virtual joysticks' thumb pads that show, in tree order.
    QList<QQuickItem*> joystickPads() const;

private:
    void _show(const QString& tileName, bool mapIsMain) const;
};
