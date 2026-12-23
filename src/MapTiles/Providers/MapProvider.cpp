#include "MapProvider.h"

#include <cmath>

#include <QtCore/QCryptographicHash>
#include <QtCore/QLocale>
#include <QtCore/QUrl>
#include <QtCore/QtMath>

#include "QGCApplication.h"
#include "QGCLoggingCategory.h"
#include "QGCTileSet.h"

QGC_LOGGING_CATEGORY(MapProviderLog, "MapTiles.MapProvider")

// Map ids start at 1 and are sequential.
int MapProvider::_mapIdIndex = 1;

MapProvider::MapProvider(const QString& mapName, const QString& referrer, const QString& imageFormat, quint32 averageSize, MapStyle mapStyle)
    : _mapName(mapName)
    , _referrer(referrer)
    , _imageFormat(imageFormat)
    , _averageSize(averageSize)
    , _mapStyle(mapStyle)
    , _mapId(_mapIdIndex++)
{
    // qCDebug(MapProviderLog) << Q_FUNC_INFO << this << _mapId;
}

MapProvider::~MapProvider()
{
    // qCDebug(MapProviderLog) << Q_FUNC_INFO << this << _mapId;
}

QUrl MapProvider::getTileURL(int x, int y, int zoom) const
{
    return QUrl(_getURL(x, y, zoom));
}

QString MapProvider::_labelLanguage()
{
    const QGCApplication* const app = qgcApp();  // Null in lightweight unit tests
    const QLocale locale = app ? app->getCurrentLanguage() : QLocale();
    const QStringList uiLanguages = locale.uiLanguages();
    // By way of the locale's name, which has no script: Bing answers a request for "de-Latn-DE" with English labels
    const QLocale language = uiLanguages.isEmpty() ? locale : QLocale(uiLanguages.constFirst());
    if (language.language() == QLocale::C) {
        return QStringLiteral("en-US");
    }
    return language.name().replace(QLatin1Char('_'), QLatin1Char('-'));
}

QString MapProvider::getImageFormat(QByteArrayView image) const
{
    static constexpr QByteArrayView pngSignature("\x89\x50\x4E\x47\x0D\x0A\x1A\x0A");
    if (image.startsWith(pngSignature)) {
        return QStringLiteral("png");
    }

    static constexpr QByteArrayView jpegSignature("\xFF\xD8\xFF");
    if (image.startsWith(jpegSignature)) {
        return QStringLiteral("jpg");
    }

    static constexpr QByteArrayView gifSignature("\x47\x49\x46\x38");
    if (image.startsWith(gifSignature)) {
        return QStringLiteral("gif");
    }

    static constexpr QByteArrayView riffSignature("RIFF");
    static constexpr QByteArrayView webpSignature("WEBP");
    if ((image.size() >= 12) && image.startsWith(riffSignature) && (image.sliced(8, 4) == webpSignature)) {
        return QStringLiteral("webp");
    }

    // Not an image this knows, such as an error page a server sent with HTTP 200: empty, so that
    // the body is not saved as a tile. The provider's declared format must not stand in: it would
    // put a name to any body at all.
    return QString();
}

QString MapProvider::_tileXYToQuadKey(int tileX, int tileY, int levelOfDetail) const
{
    QString quadKey;
    for (int i = levelOfDetail; i > 0; i--) {
        char digit = '0';
        const int mask = 1 << (i - 1);

        if ((tileX & mask) != 0) {
            digit++;
        }
        if ((tileY & mask) != 0) {
            digit += 2;
        }

        (void) quadKey.append(digit);
    }

    return quadKey;
}

int MapProvider::_getServerNum(int x, int y, int max) const
{
    return (x + 2 * y) % max;
}

bool MapProvider::_isImage(QByteArrayView image, qsizetype size, QByteArrayView sha256)
{
    return (image.size() == size) && (QCryptographicHash::hash(image, QCryptographicHash::Sha256).toHex() == sha256);
}

int MapProvider::long2tileX(double lon, int z) const
{
    return static_cast<int>(floor((lon + 180.0) / 360.0 * pow(2.0, z)));
}

int MapProvider::lat2tileY(double lat, int z) const
{
    return static_cast<int>(floor((1.0 - log(tan(lat * M_PI / 180.0) + 1.0 / cos(lat * M_PI / 180.0)) / M_PI) / 2.0 * pow(2.0, z)));
}

double MapProvider::tileX2long(int x, int z) const
{
    return x / std::pow(2.0, z) * 360.0 - 180.0;
}

double MapProvider::tileY2lat(int y, int z) const
{
    const double n = M_PI - 2.0 * M_PI * y / std::pow(2.0, z);
    return qRadiansToDegrees(std::atan(std::sinh(n)));
}

QGCTileSet MapProvider::getTileCount(int zoom, double topleftLon, double topleftLat, double bottomRightLon, double bottomRightLat) const
{
    // Past maximumZoom() the server only has a placeholder: counting these tiles would make an
    // offline download save (and a user pay for) blank levels.
    if (!hasServer() || (zoom > maximumZoom())) {
        return QGCTileSet();
    }

    QGCTileSet set;
    set.tileX0 = long2tileX(topleftLon, zoom);
    set.tileY0 = lat2tileY(topleftLat, zoom);
    set.tileX1 = long2tileX(bottomRightLon, zoom);
    set.tileY1 = lat2tileY(bottomRightLat, zoom);

    set.tileCount = (static_cast<quint64>(set.tileX1) - static_cast<quint64>(set.tileX0) + 1) * (static_cast<quint64>(set.tileY1) - static_cast<quint64>(set.tileY0) + 1);

    set.tileSize = getAverageSize() * set.tileCount;
    return set;
}

// Resolution math: https://wiki.openstreetmap.org/wiki/Slippy_map_tilenames#Resolution_and_Scale
