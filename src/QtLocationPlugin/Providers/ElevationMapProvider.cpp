#include "ElevationMapProvider.h"

#include <QtCore/QDir>
#include <QtCore/QTemporaryFile>
#include <QtGui/QImage>

QByteArray QGCTerrainElevationProvider::serialize(const QByteArray& image) const
{
    QImage tile;
    const bool usable =
        tile.loadFromData(image, "PNG") && (tile.width() == kTileSizePixels) && (tile.height() == kTileSizePixels);
    return usable ? image : QByteArray();
}

QString QGCTerrainElevationProvider::_getURL(int x, int y, int zoom) const
{
    return QStringLiteral("%1/terrarium/%2/%3/%4.png").arg(kProviderURL).arg(zoom).arg(x).arg(y);
}
