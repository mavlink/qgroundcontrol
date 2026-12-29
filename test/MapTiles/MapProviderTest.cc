#include "MapProviderTest.h"

#include <memory>

#include <QtCore/QLocale>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QUrlQuery>
#include <QtCore/QtMath>

#include "AppSettings.h"
#include "ElevationMapProvider.h"
#include "EsriMapProvider.h"
#include "Fact.h"
#include "GenericMapProvider.h"
#include "MapProvider.h"
#include "QGCMapEngineManager.h"
#include "QGCMapUrlEngine.h"
#include "QGCTileSet.h"
#include "SettingsManager.h"

class TestableMapProvider : public MapProvider
{
public:
    explicit TestableMapProvider(const QString& name = QStringLiteral("TestProvider"), const QString& imageFormat = QStringLiteral("png"), quint32 avgSize = QGC_AVERAGE_TILE_SIZE)
        : MapProvider(name, QString(), imageFormat, avgSize, MapProvider::CustomMap)
    {}

    using MapProvider::_getServerNum;
    using MapProvider::_tileXYToQuadKey;

private:
    QString _getURL(int, int, int) const override { return {}; }
};

// --- Image format detection ---

void MapProviderTest::_testProviderLayerUrls_data()
{
    QTest::addColumn<QString>("providerType");
    QTest::addColumn<QString>("expectedPart");
    QTest::newRow("japan-standard") << QStringLiteral("Japan-GSI Contour") << QStringLiteral("/xyz/std/6/53/23.png");
    QTest::newRow("japan-photo") << QStringLiteral("Japan-GSI Seamless") << QStringLiteral("/xyz/seamlessphoto/6/53/23.jpg");
    QTest::newRow("statkart-topo") << QStringLiteral("Statkart Topo") << QStringLiteral("/v1/wmts/1.0.0/topo/default/webmercator/6/23/53.png");
    QTest::newRow("statkart-basemap") << QStringLiteral("Statkart Basemap") << QStringLiteral("/v1/wmts/1.0.0/topo/default/webmercator/6/23/53.png");
    QTest::newRow("vworld") << QStringLiteral("VWorld Street Map") << QStringLiteral("/Base/6/23/53.png");
    QTest::newRow("opentopomap") << QStringLiteral("OpenTopoMap") << QStringLiteral("/6/53/23.png");
    QTest::newRow("nsw-topo") << QStringLiteral("NSW Topo") << QStringLiteral("/NSW_Topo_Map/MapServer/tile/6/23/53");
    // Not cia_w, the labels for img_w
    QTest::newRow("tianditu-road") << QStringLiteral("TianDiTu Road") << QStringLiteral("&T=vec_w&x=53&y=23&l=6");
}

void MapProviderTest::_testProviderLayerUrls()
{
    QFETCH(QString, providerType);
    QFETCH(QString, expectedPart);
    AppSettings* const appSettings = SettingsManager::instance()->appSettings();
    appSettings->vworldToken()->setRawValue(QStringLiteral("token"));
    appSettings->tiandituToken()->setRawValue(QStringLiteral("token"));
    const QString url = UrlFactory::getTileURL(providerType, 53, 23, 6).toString();
    QVERIFY2(url.endsWith(expectedPart), qPrintable(url));
}

void MapProviderTest::_testLabelsAreInTheLanguageOfQGC_data()
{
    QTest::addColumn<int>("language");
    QTest::addColumn<QString>("tag");
    QTest::newRow("German") << static_cast<int>(QLocale::German) << QStringLiteral("de-DE");
    QTest::newRow("Chinese, whose locale names a script") << static_cast<int>(QLocale::Chinese) << QStringLiteral("zh-CN");
}

void MapProviderTest::_testLabelsAreInTheLanguageOfQGC()
{
    QFETCH(int, language);
    QFETCH(QString, tag);

    // Which translations there are depends on the Qt installation, and a change asks the user to restart
    ignoreLogMessage("API.QGCApplication", QtWarningMsg, QRegularExpression(QStringLiteral("localization for")));
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg, QRegularExpression(QStringLiteral(".*")));
    const QLocale defaultLocale;
    const auto restoreDefaultLocale = qScopeGuard([&defaultLocale]() { QLocale::setDefault(defaultLocale); });
    SettingsManager::instance()->appSettings()->qLocaleLanguage()->setRawValue(language);

    const QUrlQuery bingQuery(UrlFactory::getTileURL(QStringLiteral("Bing Road"), 53, 23, 6));
    QCOMPARE(bingQuery.queryItemValue(QStringLiteral("mkt")), tag);
    // Google has its parameters in the path
    const QUrlQuery googleQuery(UrlFactory::getTileURL(QStringLiteral("Google Hybrid"), 53, 23, 6).fileName());
    QCOMPARE(googleQuery.queryItemValue(QStringLiteral("hl")), tag);
}

void MapProviderTest::_testGetImageFormatPng()
{
    TestableMapProvider p;
    const QByteArray png(
        "\x89\x50\x4E\x47\x0D\x0A\x1A\x0A"
        "rest_of_data",
        20);
    QCOMPARE(p.getImageFormat(png), QStringLiteral("png"));
}

void MapProviderTest::_testGetImageFormatJpeg()
{
    TestableMapProvider p;
    const QByteArray jpeg(
        "\xFF\xD8\xFF\xE0"
        "jpeg_data",
        13);
    QCOMPARE(p.getImageFormat(jpeg), QStringLiteral("jpg"));
}

void MapProviderTest::_testGetImageFormatGif()
{
    TestableMapProvider p;
    const QByteArray gif("GIF89a_data", 11);
    QCOMPARE(p.getImageFormat(gif), QStringLiteral("gif"));
}

void MapProviderTest::_testGetImageFormatWebp()
{
    TestableMapProvider p;
    const QByteArray webp("RIFF____WEBP", 12);
    QCOMPARE(p.getImageFormat(webp), QStringLiteral("webp"));
}

void MapProviderTest::_testGetImageFormatUnknownBodyIsNotNamed()
{
    // The declared format must not stand in: the body would be saved as a tile
    TestableMapProvider p(QStringLiteral("Test"), QStringLiteral("png"));
    QVERIFY(p.getImageFormat(QByteArray("<html>Sign in to continue</html>")).isEmpty());
    QVERIFY(p.getImageFormat(QByteArray("RIFF____WAVE", 12)).isEmpty());
}

void MapProviderTest::_testGetImageFormatTooSmall()
{
    TestableMapProvider p;
    QVERIFY(p.getImageFormat(QByteArray("AB")).isEmpty());
    QVERIFY(p.getImageFormat(QByteArray()).isEmpty());
}

// --- Web Mercator coordinate math ---
// Reference: https://wiki.openstreetmap.org/wiki/Slippy_map_tilenames

void MapProviderTest::_testLong2tileXZoom0()
{
    TestableMapProvider p;
    QCOMPARE(p.long2tileX(0.0, 0), 0);
    QCOMPARE(p.long2tileX(-180.0, 0), 0);
}

void MapProviderTest::_testLong2tileXZoom1()
{
    TestableMapProvider p;
    // lon=0 at z=1: (0+180)/360 * 2 = 1.0 → floor = 1
    QCOMPARE(p.long2tileX(0.0, 1), 1);
    // lon=-180 at z=1: (−180+180)/360 * 2 = 0.0 → floor = 0
    QCOMPARE(p.long2tileX(-180.0, 1), 0);
}

void MapProviderTest::_testLong2tileXNegative()
{
    TestableMapProvider p;
    // NYC longitude: floor((-73.9857+180)/360 * 1024) = floor(301.48...) = 301
    QCOMPARE(p.long2tileX(-73.9857, 10), 301);
}

void MapProviderTest::_testLong2tileXBoundary180()
{
    TestableMapProvider p;
    // lon just below 180 at z=10: should be 2^10 - 1 = 1023
    QCOMPARE(p.long2tileX(179.999, 10), 1023);
}

void MapProviderTest::_testLat2tileYEquator()
{
    TestableMapProvider p;
    // lat=0 at z=1: (1 - log(tan(0) + 1/cos(0))/π) / 2 * 2 = (1 - 0)/2 * 2 = 1
    QCOMPARE(p.lat2tileY(0.0, 1), 1);
}

void MapProviderTest::_testLat2tileYNorthern()
{
    TestableMapProvider p;
    // NYC latitude 40.7128 at z=10
    QCOMPARE(p.lat2tileY(40.7128, 10), 385);
}

void MapProviderTest::_testLat2tileYPoles()
{
    TestableMapProvider p;
    // Near north pole at z=1 → tile 0
    QCOMPARE(p.lat2tileY(85.05, 1), 0);
    // Near south pole at z=1 → tile 1
    QCOMPARE(p.lat2tileY(-85.05, 1), 1);
}

// --- Tile count ---

void MapProviderTest::_testGetTileCountSingleTile()
{
    TestableMapProvider p;
    // At z=1, tile (1,1) covers lon=[0,180), lat≈[-85.05,0).
    // Use a bbox entirely within that tile.
    const auto set = p.getTileCount(1, 10.0, -10.0, 20.0, -20.0);
    QCOMPARE(set.tileCount, static_cast<quint64>(1));
}

void MapProviderTest::_testGetTileCountMultipleTiles()
{
    TestableMapProvider p;
    // z=1: full world = 2x2 = 4 tiles
    const auto set = p.getTileCount(1, -179.9, 85.0, 179.9, -85.0);
    QCOMPARE(set.tileCount, static_cast<quint64>(4));
}

void MapProviderTest::_testGetTileCountSizeMatchesAvg()
{
    TestableMapProvider p(QStringLiteral("Test"), QStringLiteral("png"), 5000);
    const auto set = p.getTileCount(1, -179.9, 85.0, 179.9, -85.0);
    QCOMPARE(set.tileSize, set.tileCount * static_cast<quint64>(5000));
}

// --- QuadKey encoding ---

void MapProviderTest::_testQuadKeyLevel1()
{
    TestableMapProvider p;
    QCOMPARE(p._tileXYToQuadKey(0, 0, 1), QStringLiteral("0"));
    QCOMPARE(p._tileXYToQuadKey(1, 0, 1), QStringLiteral("1"));
    QCOMPARE(p._tileXYToQuadKey(0, 1, 1), QStringLiteral("2"));
    QCOMPARE(p._tileXYToQuadKey(1, 1, 1), QStringLiteral("3"));
}

void MapProviderTest::_testQuadKeyLevel3()
{
    TestableMapProvider p;
    // (3,5,3): level 3, mask=4,2,1
    // i=3: mask=4; tileX=3 (011), 3&4=0; tileY=5 (101), 5&4=4≠0 → digit='0'+2='2'
    // i=2: mask=2; 3&2=2≠0 → +1; 5&2=0 → digit='1'
    // i=1: mask=1; 3&1=1≠0 → +1; 5&1=1≠0 → +2; digit='3'
    QCOMPARE(p._tileXYToQuadKey(3, 5, 3), QStringLiteral("213"));
}

void MapProviderTest::_testQuadKeyLevel0()
{
    TestableMapProvider p;
    QCOMPARE(p._tileXYToQuadKey(0, 0, 0), QString());
}

// --- Server number ---

void MapProviderTest::_testGetServerNumBasic()
{
    TestableMapProvider p;
    // (x + 2*y) % max
    QCOMPARE(p._getServerNum(0, 0, 4), 0);
    QCOMPARE(p._getServerNum(1, 0, 4), 1);
    QCOMPARE(p._getServerNum(0, 1, 4), 2);
    QCOMPARE(p._getServerNum(1, 1, 4), 3);
}

void MapProviderTest::_testGetServerNumWrap()
{
    TestableMapProvider p;
    // (5 + 2*3) % 4 = 11 % 4 = 3
    QCOMPARE(p._getServerNum(5, 3, 4), 3);
    // max=1 always returns 0
    QCOMPARE(p._getServerNum(99, 99, 1), 0);
}

// --- Getters ---

void MapProviderTest::_testGettersReturnConstructorValues()
{
    TestableMapProvider p(QStringLiteral("MyMap"), QStringLiteral("jpg"), 7777);
    QCOMPARE(p.getMapName(), QStringLiteral("MyMap"));
    QCOMPARE(p.getAverageSize(), static_cast<quint32>(7777));
    QCOMPARE(p.getMapStyle(), MapProvider::CustomMap);
    QVERIFY(!p.isElevationProvider());
    QVERIFY(p.getMapId() > 0);
}

// --- Provider zoom limit ---

void MapProviderTest::_testMaximumZoom_data()
{
    QTest::addColumn<QString>("providerType");
    QTest::addColumn<int>("maximumZoom");

    // TianDiTu and OpenTopoMap answer a request for a deeper tile with a placeholder image, the others with an error
    QTest::newRow("OpenStreetMap") << QStringLiteral("OpenStreetMap") << 19;
    QTest::newRow("Japan-GSI Relief") << QStringLiteral("Japan-GSI Relief") << 15;
    QTest::newRow("TianDiTu") << QStringLiteral("TianDiTu Satellite") << 18;
    QTest::newRow("OpenTopoMap") << QStringLiteral("OpenTopoMap") << 17;
    QTest::newRow("NSW Topo") << QStringLiteral("NSW Topo") << 16;
    QTest::newRow("a map of unknown depth") << QStringLiteral("Bing Road") << QGC_MAX_MAP_ZOOM;
}

void MapProviderTest::_testMaximumZoom()
{
    QFETCH(QString, providerType);
    QFETCH(int, maximumZoom);

    const SharedMapProvider provider = UrlFactory::getMapProviderFromProviderType(providerType);
    QVERIFY(provider);
    QCOMPARE(provider->maximumZoom(), maximumZoom);
    QVERIFY(provider->getTileCount(maximumZoom, 119.3, 29.2, 119.5, 29.0).tileCount > 0);
    QCOMPARE(provider->getTileCount(maximumZoom + 1, 119.3, 29.2, 119.5, 29.0).tileCount, quint64(0));
}

void MapProviderTest::_testElevationMaximumZoom()
{
    const SharedMapProvider provider = UrlFactory::getMapProviderFromProviderType(QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey));
    QVERIFY(provider);
    QCOMPARE(provider->maximumZoom(), QGCTerrainElevationProvider::kMaxZoom);
}

void MapProviderTest::_testNoUrlWithoutTheUsersAccess()
{
    AppSettings* const appSettings = SettingsManager::instance()->appSettings();
    appSettings->vworldToken()->setRawValue(QString());
    appSettings->mapboxToken()->setRawValue(QStringLiteral("token"));
    appSettings->mapboxAccount()->setRawValue(QStringLiteral("account"));
    appSettings->mapboxStyle()->setRawValue(QString());

    QVERIFY(UrlFactory::getTileURL(QStringLiteral("VWorld Street Map"), 873, 396, 10).isEmpty());
    QVERIFY(UrlFactory::getTileURL(QStringLiteral("Mapbox Custom"), 873, 396, 10).isEmpty());
    const SharedMapProvider mapboxCustom = UrlFactory::getMapProviderFromProviderType(QStringLiteral("Mapbox Custom"));
    QVERIFY(!mapboxCustom->isConfigured());

    appSettings->mapboxStyle()->setRawValue(QStringLiteral("style"));
    QVERIFY(mapboxCustom->isConfigured());
    QVERIFY(!UrlFactory::getTileURL(QStringLiteral("Mapbox Custom"), 873, 396, 10).isEmpty());
}

// --- Tile hashes ---

void MapProviderTest::_testTileHashNamesTheSource()
{
    AppSettings* const appSettings = SettingsManager::instance()->appSettings();
    const auto customHash = [] { return UrlFactory::getTileHash(QStringLiteral("CustomURL Custom"), 1, 2, 3); };
    const auto mapboxHash = [] { return UrlFactory::getTileHash(QStringLiteral("Mapbox Custom"), 1, 2, 3); };

    appSettings->customURL()->setRawValue(QString());
    QCOMPARE(customHash().size(), UrlFactory::kHashLengthWithoutSource);
    appSettings->customURL()->setRawValue(QStringLiteral("https://a.example/{z}/{x}/{y}.png"));
    const QString hashOfA = customHash();
    appSettings->customURL()->setRawValue(QStringLiteral("https://b.example/{z}/{x}/{y}.png"));
    QCOMPARE_NE(customHash(), hashOfA);
    // An offline set that is older than the change
    QCOMPARE(UrlFactory::tileHashOfCurrentSource(hashOfA), customHash());

    // The account and the style name the source, and not where one ends and the other starts
    appSettings->mapboxAccount()->setRawValue(QStringLiteral("ab"));
    appSettings->mapboxStyle()->setRawValue(QStringLiteral("c"));
    const QString hashOfC = mapboxHash();
    appSettings->mapboxAccount()->setRawValue(QStringLiteral("a"));
    appSettings->mapboxStyle()->setRawValue(QStringLiteral("bc"));
    QCOMPARE_NE(mapboxHash(), hashOfC);

    // The caches of users have the hashes of the other maps
    QCOMPARE(UrlFactory::getTileHash(QStringLiteral("Bing Road"), 1, 2, 3).size(), UrlFactory::kHashLengthWithoutSource);
}

// --- Offline tile sets ---

void MapProviderTest::_testOfflineTileSetsAreOfMapsThatAllowThem()
{
    QStringList downloadable = UrlFactory::getProviderTypes();
    // The operators of their servers forbid it, or are not known to allow it
    for (const QString& type : {QStringLiteral("OpenStreetMap"), QStringLiteral("OpenTopoMap"), QStringLiteral("NSW Topo")}) {
        QVERIFY2(downloadable.removeOne(type), qPrintable(type));
    }
    // Has no server
    QVERIFY(downloadable.removeOne(QStringLiteral("MBTiles Imported")));
    QVERIFY(downloadable.removeOne(QStringLiteral("QGC Terrain")));
    QCOMPARE(QGCMapEngineManager::mapList(), downloadable);
}

// --- Credits ---

void MapProviderTest::_testMapsOfKnownSourcesHaveACredit()
{
    // The user sets the URL of the one and imports the files of the other, which can name whom to credit
    const QStringList unknownSource = {QStringLiteral("CustomURL Custom"), QStringLiteral("MBTiles Imported")};
    for (const SharedMapProvider& provider : UrlFactory::getProviders()) {
        QVERIFY2(provider->attribution().isEmpty() == unknownSource.contains(provider->getMapName()), qPrintable(provider->getMapName()));
    }

    QCOMPARE(QGCMapEngineManager::mapAttribution(QStringLiteral("OpenStreetMap")), QStringLiteral("© OpenStreetMap contributors"));
    // Mapbox asks for one more on its satellite styles
    QCOMPARE(QGCMapEngineManager::mapAttribution(QStringLiteral("Mapbox Streets")), QStringLiteral("© Mapbox © OpenStreetMap"));
    QCOMPARE(QGCMapEngineManager::mapAttribution(QStringLiteral("Mapbox Hybrid")), QStringLiteral("© Mapbox © OpenStreetMap © Maxar"));
}

// --- Tile requests ---

void MapProviderTest::_testRequestIdentity_data()
{
    QTest::addColumn<QString>("providerType");
    QTest::addColumn<bool>("namesApplication");
    QTest::addColumn<bool>("hasReferer");

    // Refuses a request that poses as a browser, or as one of its own web site
    QTest::newRow("OpenStreetMap") << QStringLiteral("OpenStreetMap") << true << false;
    QTest::newRow("OpenTopoMap") << QStringLiteral("OpenTopoMap") << true << false;
    // Answers 403 to a browser
    QTest::newRow("TianDiTu") << QStringLiteral("TianDiTu Satellite") << true << true;
    QTest::newRow("Bing") << QStringLiteral("Bing Road") << false << true;
}

void MapProviderTest::_testRequestIdentity()
{
    QFETCH(QString, providerType);
    QFETCH(bool, namesApplication);
    QFETCH(bool, hasReferer);

    const QNetworkRequest request = UrlFactory::getNetworkRequest(UrlFactory::getMapIdFromProviderType(providerType), 53, 23, 6);
    QCOMPARE(request.header(QNetworkRequest::UserAgentHeader).toString() == QStringLiteral("QGroundControl"), namesApplication);
    QCOMPARE(request.hasRawHeader("Referer"), hasReferer);
}

void MapProviderTest::_testTileUrlScheme_data()
{
    QTest::addColumn<QString>("providerType");
    QTest::addColumn<QString>("scheme");

    // A request tells where the user looks and often holds a token, so it goes over HTTPS. The exceptions:
    const QStringList plainHttp = {
        // Not known to serve tiles over HTTPS, which takes a key to find out
        QStringLiteral("VWorld Street Map"),
        QStringLiteral("VWorld Satellite Map"),
    };
    for (const SharedMapProvider& provider : UrlFactory::getProviders()) {
        const QString type = provider->getMapName();
        // The URL of this one is the user's
        if (provider->hasServer() && (type != QStringLiteral("CustomURL Custom"))) {
            QTest::newRow(qPrintable(type)) << type << (plainHttp.contains(type) ? QStringLiteral("http") : QStringLiteral("https"));
        }
    }
}

void MapProviderTest::_testTileUrlScheme()
{
    QFETCH(QString, providerType);
    QFETCH(QString, scheme);

    // These have no URL without a token
    AppSettings* const appSettings = SettingsManager::instance()->appSettings();
    appSettings->mapboxToken()->setRawValue(QStringLiteral("token"));
    appSettings->mapboxAccount()->setRawValue(QStringLiteral("account"));
    appSettings->mapboxStyle()->setRawValue(QStringLiteral("style"));
    appSettings->vworldToken()->setRawValue(QStringLiteral("token"));
    appSettings->tiandituToken()->setRawValue(QStringLiteral("token"));

    // A tile in Korea: VWorld has a URL for no other
    QCOMPARE(UrlFactory::getTileURL(providerType, 873, 396, 10).scheme(), scheme);
}

void MapProviderTest::_testTileIsNoPlaceholder()
{
    // These pictures are told by their content: a tile of the same size is a tile
    QVERIFY(!EsriWorldSatelliteMapProvider().isNoTileImage(QByteArray(2521, 'x')));
    for (const qsizetype refusalSize : {6672, 6725}) {
        QVERIFY(!OpenStreetMapProvider().isRefusalImage(QByteArray(refusalSize, 'x')));
    }
}

UT_REGISTER_TEST(MapProviderTest)
