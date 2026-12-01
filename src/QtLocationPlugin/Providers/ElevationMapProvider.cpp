#include "ElevationMapProvider.h"

#include <QtCore/QDir>
#include <QtCore/QTemporaryFile>
#include <QtGui/QImage>

QByteArray QGCTerrainElevationProvider::serialize(const QByteArray& image) const
{
    return decodeTileImage(image).isNull() ? QByteArray() : image;
}

QImage QGCTerrainElevationProvider::decodeTileImage(const QByteArray& body)
{
    QImage tile;
    if (!tile.loadFromData(body, "PNG") || (tile.width() != kTileSizePixels) || (tile.height() != kTileSizePixels)) {
        return QImage();
    }
    return tile;
}

QString QGCTerrainElevationProvider::_getURL(int x, int y, int zoom) const
{
    return QStringLiteral("%1/terrarium/%2/%3/%4.png").arg(kProviderURL).arg(zoom).arg(x).arg(y);
}
