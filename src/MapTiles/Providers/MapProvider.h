#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QByteArrayView>
#include <QtCore/QList>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QUrl>

#include "QGCTileSet.h"

#define QGC_MAX_MAP_ZOOM 23
static constexpr const quint32 QGC_AVERAGE_TILE_SIZE = 13652;

class Fact;

class MapProvider
{
public:
    enum MapStyle
    {
        NoMap = 0,
        StreetMap,
        SatelliteMapDay,
        SatelliteMapNight,
        TerrainMap,
        HybridMap,
        TransitMap,
        GrayStreetMap,
        PedestrianMap,
        CarNavigationMap,
        CycleMap,
        CustomMap = 100
    };

    MapProvider(const QString& mapName, const QString& referrer, const QString& imageFormat, quint32 averageSize = QGC_AVERAGE_TILE_SIZE, MapStyle mapStyle = CustomMap);
    virtual ~MapProvider();

    QUrl getTileURL(int x, int y, int zoom) const;

    /// The image format of @a image from its first bytes, or empty if it is no image this knows:
    /// such a body, for instance an error page sent with HTTP 200, must not be saved as a tile
    QString getImageFormat(QByteArrayView image) const;

    // TODO: Download Random Tile And Use That Size Instead?
    quint32 getAverageSize() const { return _averageSize; }

    MapStyle getMapStyle() const { return _mapStyle; }
    const QString& getMapName() const { return _mapName; }

    /// Position in the provider list: it changes with the list
    int getMapId() const { return _mapId; }

    /// Permanent number the tile cache stores with every tile, tile set and pending download
    int cacheId() const { return _cacheId; }
    const QString& getReferrer() const { return _referrer; }
    /// The settings in which the user names the source of the tiles. None for a provider with a fixed source. The tiles
    /// of each source have hashes of their own (UrlFactory::sourceSuffix).
    virtual QList<Fact*> sourceSettings() const { return {}; }

    /// The setting of the access token that the server asks for. Null if it asks for none.
    virtual Fact* tokenSetting() const { return nullptr; }

    /// False while a setting that every tile address needs, as an access token, is empty
    virtual bool isConfigured() const { return true; }

    /// The credit that the provider asks for where its tiles are shown. Empty where it is not known who to credit.
    virtual QString attribution() const { return QString(); }

    /// Address of a list of who supplied the data of which area (MapSuppliers). Empty where there is none that can be
    /// had without an account.
    virtual QUrl supplierListUrl() const { return QUrl(); }
    /// The credit that names @a suppliers, those of the area shown
    virtual QString attributionOf(const QStringList& suppliers) const
    {
        Q_UNUSED(suppliers);
        return attribution();
    }

    virtual QByteArray getToken() const { return QByteArray(); }

    virtual int long2tileX(double lon, int z) const;
    virtual int lat2tileY(double lat, int z) const;
    virtual double tileX2long(int x, int z) const;
    virtual double tileY2lat(int y, int z) const;

    virtual bool isElevationProvider() const { return false; }

    /// False for a map all of whose tiles are in the tile cache: a tile that is not there does not exist
    virtual bool hasServer() const { return true; }

    /// False for a map whose tiles must not be downloaded ahead of being looked at, for an offline tile set
    virtual bool allowsOfflineDownload() const { return hasServer(); }

    /// Finest zoom the provider has imagery for anywhere, where that is known. Past it the server answers with an
    /// error or a placeholder, so tiles must be shown from this level rather than requested.
    virtual int maximumZoom() const { return QGC_MAX_MAP_ZOOM; }

    /// True if the provider's tiles are replaced in place on its server. The tile cache then
    /// records which data version its tiles of this provider belong to.
    virtual bool hasDataVersion() const { return false; }

    /// User-Agent to send with tile requests, or nullptr for the default browser-like one.
    /// A provider whose server rejects that default overrides this.
    virtual const char* userAgent() const { return nullptr; }

    /// True for a picture that the server sends, with the HTTP status of a tile, where it has no imagery. A coarser
    /// tile is to be shown in its place.
    virtual bool isNoTileImage(QByteArrayView image) const
    {
        Q_UNUSED(image);
        return false;
    }

    /// True for a picture that the server sends in place of a tile, with the HTTP status of one, when it refuses the
    /// request. It must not be saved as a tile, and one that was saved must be fetched again.
    virtual bool isRefusalImage(QByteArrayView image) const
    {
        Q_UNUSED(image);
        return false;
    }

    virtual QGCTileSet getTileCount(int zoom, double topleftLon, double topleftLat, double bottomRightLon, double bottomRightLat) const;

protected:
    QString _tileXYToQuadKey(int tileX, int tileY, int levelOfDetail) const;
    int _getServerNum(int x, int y, int max) const;
    /// Whether @a image is the one of that size and SHA-256 (in lower case hex). The size spares hashing other images.
    static bool _isImage(QByteArrayView image, qsizetype size, QByteArrayView sha256);

    /// The language that a request names for the labels of its tile: the one QGroundControl is in, as "de-DE"
    static QString _labelLanguage();

    virtual QString _getURL(int x, int y, int zoom) const = 0;

    const QString _mapName;
    const QString _referrer;
    const QString _imageFormat;
    const quint32 _averageSize;
    const MapStyle _mapStyle;
    const int _mapId;

private:
    friend class UrlFactory;

    int _cacheId = -1;
    static int _mapIdIndex;
};
