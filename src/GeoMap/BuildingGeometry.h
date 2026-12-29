#pragma once

#include <QtCore/QList>
#include <QtCore/QRectF>
#include <QtCore/QTimer>
#include <QtQmlIntegration/qqmlintegration.h>
#include <QtQuick3D/QQuick3DGeometry>

#include "BuildingTile.h"

class SurfacePatchModel;

Q_MOC_INCLUDE("SurfacePatchModel.h")

/// The buildings of a tile, each standing on the lowest ground around it.
///
/// Heights are true meters above the terrain data's zero, not above the tile's anchor: place the model at the anchor
/// at altitude 0, under a node with the terrain's z scale.
class BuildingGeometry : public QQuick3DGeometry
{
    Q_OBJECT
    QML_ELEMENT

    friend class BuildingGeometryTest;

    // clang-format off
    Q_PROPERTY(SurfacePatchModel* surfaceModel READ surfaceModel WRITE setSurfaceModel NOTIFY surfaceModelChanged)
    Q_PROPERTY(BuildingTile       tile         READ tile         WRITE setTile         NOTIFY tileChanged)
    // clang-format on

public:
    explicit BuildingGeometry(QQuick3DObject* parent = nullptr);

    SurfacePatchModel* surfaceModel() const { return _surfaceModel; }

    void setSurfaceModel(SurfacePatchModel* surfaceModel);

    BuildingTile tile() const { return _tile; }

    void setTile(const BuildingTile& tile);

signals:
    void surfaceModelChanged();
    void tileChanged();

private:
    void _scheduleRebuild(int delayMs);
    void _rebuild();
    float _groundHeight(const BuildingTile::Building& building) const;

    bool _isInRegion(const QRectF& worldRect) const;

    static constexpr int kTerrainDelayMs = 200;  ///< Terrain tiles arrive in bursts, each of which can move any building

    SurfacePatchModel* _surfaceModel = nullptr;
    BuildingTile _tile;
    QRectF _groundBounds;         ///< World rect that the ground is sampled in
    QList<float> _groundHeights;  ///< Of each building in the vertex data
    QTimer _rebuildTimer;
};
