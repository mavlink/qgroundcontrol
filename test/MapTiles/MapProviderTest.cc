#include "MapProviderTest.h"

#include <array>
#include <memory>

#include <QtCore/QLocale>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtCore/QUrlQuery>
#include <QtCore/QtMath>

#include "AppSettings.h"
#include "Fact.h"
#include "GenericMapProvider.h"
#include "MapProvider.h"
#include "QGCMapUrlEngine.h"
#include "QGCTileSet.h"
#include "SettingsManager.h"
#include "TianDiTuProvider.h"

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
    QTest::addColumn<int>("provider");
    QTest::addColumn<QString>("expectedPath");
    QTest::newRow("japan-standard") << 0 << QStringLiteral("/xyz/std/6/53/23.png");
    QTest::newRow("japan-photo") << 1 << QStringLiteral("/xyz/seamlessphoto/6/53/23.jpg");
    QTest::newRow("statkart-topo") << 2 << QStringLiteral("/v1/wmts/1.0.0/topo/default/webmercator/6/23/53.png");
    QTest::newRow("statkart-basemap") << 3 << QStringLiteral("/v1/wmts/1.0.0/topo/default/webmercator/6/23/53.png");
    QTest::newRow("mapquest") << 4 << QStringLiteral("/tiles/1.0.0/map/6/53/23.jpg");
    QTest::newRow("vworld") << 5 << QStringLiteral("/Base/6/23/53.png");
}

void MapProviderTest::_testProviderLayerUrls()
{
    QFETCH(int, provider);
    QFETCH(QString, expectedPath);
    const std::array<std::shared_ptr<MapProvider>, 6> providers = {
        std::make_shared<JapanStdMapProvider>(),     std::make_shared<JapanSeamlessMapProvider>(), std::make_shared<StatkartTopoMapProvider>(),
        std::make_shared<StatkartBaseMapProvider>(), std::make_shared<MapQuestMapMapProvider>(),   std::make_shared<VWorldStreetMapProvider>()};
    QVERIFY(providers[provider]->getTileURL(53, 23, 6).path().endsWith(expectedPath));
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
    QVERIFY(!p.isBingProvider());
    QVERIFY(p.getMapId() > 0);
}

// --- Provider zoom limit ---

void MapProviderTest::_testTianDiTuMaximumZoom()
{
    TianDiTuSatelliteProvider provider;
    // img_w / cia_w have no imagery past level 18: the server answers 200 with a placeholder image
    QCOMPARE(provider.maximumZoom(), 18);
    QVERIFY(provider.getTileCount(18, 119.3, 29.2, 119.5, 29.0).tileCount > 0);
    QCOMPARE(provider.getTileCount(19, 119.3, 29.2, 119.5, 29.0).tileCount, quint64(0));

    // Other providers are unaffected
    TestableMapProvider other;
    QCOMPARE(other.maximumZoom(), QGC_MAX_MAP_ZOOM);
    QVERIFY(other.getTileCount(19, 119.3, 29.2, 119.5, 29.0).tileCount > 0);
}

// --- TianDiTu User-Agent ---

void MapProviderTest::_testTianDiTuUserAgent()
{
    // The server answers 403 to a browser User-Agent, which is what every other provider gets,
    // so TianDiTu has to identify as the application
    TianDiTuSatelliteProvider satellite;
    QVERIFY(satellite.userAgent() != nullptr);
    QVERIFY(!QByteArray(satellite.userAgent()).contains("Mozilla"));

    TianDiTuRoadProvider road;
    QVERIFY(road.userAgent() != nullptr);

    // Other providers keep the shared default
    TestableMapProvider other;
    QVERIFY(other.userAgent() == nullptr);
}

UT_REGISTER_TEST(MapProviderTest)
