#include "UrlFactoryTest.h"

#include <algorithm>

#include <QtCore/QHash>
#include <QtCore/QSet>

#include "MapProvider.h"
#include "QGCMapUrlEngine.h"
#include "QGCTileSet.h"

static const QString kBingRoad = QStringLiteral("Bing Road");
static const QString kBingSatellite = QStringLiteral("Bing Satellite");
static const QString kBingHybrid = QStringLiteral("Bing Hybrid");
static const QString kQGCTerrain = QStringLiteral("QGC Terrain");

// --- Provider registry ---

void UrlFactoryTest::_testGetProviderTypesNotEmpty()
{
    const QStringList types = UrlFactory::getProviderTypes();
    QVERIFY(!types.isEmpty());
}

void UrlFactoryTest::_testGetProviderTypesContainsBing()
{
    const QStringList types = UrlFactory::getProviderTypes();
    QVERIFY(types.contains(kBingRoad));
    QVERIFY(types.contains(kBingSatellite));
    QVERIFY(types.contains(kBingHybrid));
}

void UrlFactoryTest::_testGetElevationProviderTypes()
{
    const QStringList elevTypes = UrlFactory::getElevationProviderTypes();
    QVERIFY(!elevTypes.isEmpty());
    QVERIFY(elevTypes.contains(kQGCTerrain));

    const QStringList allTypes = UrlFactory::getProviderTypes();
    for (const auto& t : elevTypes) {
        QVERIFY2(allTypes.contains(t), qPrintable(QStringLiteral("Elevation type '%1' not in allTypes").arg(t)));
    }
}

// --- Type <-> MapId roundtrip ---

void UrlFactoryTest::_testMapIdFromProviderTypeValid()
{
    const int id = UrlFactory::getMapIdFromProviderType(kBingRoad);
    QVERIFY(id > 0);
}

void UrlFactoryTest::_testProviderTypeFromMapIdRoundtrip()
{
    const QStringList types = UrlFactory::getProviderTypes();
    for (const auto& type : types) {
        const int id = UrlFactory::getMapIdFromProviderType(type);
        QVERIFY2(id > 0, qPrintable(QStringLiteral("Bad id for type: %1").arg(type)));
        const QString recovered = UrlFactory::getProviderTypeFromMapId(id);
        QCOMPARE(recovered, type);
    }
}

void UrlFactoryTest::_testMapIdFromEmptyType()
{
    QCOMPARE(UrlFactory::getMapIdFromProviderType(QString()), -1);
}

void UrlFactoryTest::_testMapIdFromInvalidType()
{
    expectLogMessage("MapTiles.QGCMapUrlEngine", QtWarningMsg, QRegularExpression("type not found:"));
    QCOMPARE(UrlFactory::getMapIdFromProviderType(QStringLiteral("Nonexistent")), -1);
    verifyExpectedLogMessage();
}

void UrlFactoryTest::_testProviderTypeFromInvalidId()
{
    QVERIFY(UrlFactory::getProviderTypeFromMapId(-1).isEmpty());
    expectLogMessage("MapTiles.QGCMapUrlEngine", QtWarningMsg, QRegularExpression("map id not found:"));
    QVERIFY(UrlFactory::getProviderTypeFromMapId(99999).isEmpty());
    verifyExpectedLogMessage();
}

// --- Cache id <-> ProviderType roundtrip ---

void UrlFactoryTest::_testCacheIdsArePermanent()
{
    // The tile cache stores these with every tile, tile set and pending download, so a changed
    // number hands cached tiles to another provider. Never edit or reuse one: a new provider
    // gets a new number, wherever it sits in the provider list, and a removed one keeps its row.
    // clang-format off
    const QHash<QString, int> permanentIds = {
        {QStringLiteral("Google Street Map"), 1},    {QStringLiteral("Google Satellite"), 2},
        {QStringLiteral("Google Terrain"), 3},       {QStringLiteral("Google Hybrid"), 4},
        {QStringLiteral("Google Labels"), 5},        {QStringLiteral("Bing Road"), 6},
        {QStringLiteral("Bing Satellite"), 7},       {QStringLiteral("Bing Hybrid"), 8},
        {QStringLiteral("TianDiTu labels"), 9},      {QStringLiteral("TianDiTu Satellite"), 10},
        {QStringLiteral("Statkart Topo"), 11},       {QStringLiteral("Statkart Basemap"), 12},
        {QStringLiteral("Svalbard Topo"), 13},       {QStringLiteral("Eniro Topo"), 14},
        {QStringLiteral("Esri World Street"), 15},   {QStringLiteral("Esri World Satellite"), 16},
        {QStringLiteral("Esri Terrain"), 17},        {QStringLiteral("Mapbox Streets"), 18},
        {QStringLiteral("Mapbox Light"), 19},        {QStringLiteral("Mapbox Dark"), 20},
        {QStringLiteral("Mapbox Satellite"), 21},    {QStringLiteral("Mapbox Hybrid"), 22},
        {QStringLiteral("Mapbox StreetsBasic"), 23}, {QStringLiteral("Mapbox Outdoors"), 24},
        {QStringLiteral("Mapbox Bright"), 25},       {QStringLiteral("Mapbox Custom"), 26},
        {QStringLiteral("MapQuest Map"), 27},        {QStringLiteral("MapQuest Sat"), 28},
        {QStringLiteral("VWorld Street Map"), 29},   {QStringLiteral("VWorld Satellite Map"), 30},
        {QStringLiteral("Japan-GSI Contour"), 31},   {QStringLiteral("Japan-GSI Seamless"), 32},
        {QStringLiteral("Japan-GSI Anaglyph"), 33},  {QStringLiteral("Japan-GSI Slope"), 34},
        {QStringLiteral("Japan-GSI Relief"), 35},    {QStringLiteral("LINZ Basemap"), 36},
        {QStringLiteral("OpenStreetMap"), 37},       {QStringLiteral("OpenAIP"), 38},
        {QStringLiteral("CustomURL Custom"), 39},    {QStringLiteral("Copernicus"), 40},
        {QStringLiteral("Terrarium"), 41},           {QStringLiteral("QGC Terrain"), 42},
        {QStringLiteral("MBTiles Imported"), 43},    {QStringLiteral("TianDiTu Road"), 44},
        {QStringLiteral("OpenTopoMap"), 45},         {QStringLiteral("NSW Topo"), 46},
    };
    // clang-format on

    // The whole table, not only the providers of this build: some are compiled out or removed
    const QList<int> numbers = permanentIds.values();
    QCOMPARE(QSet<int>(numbers.cbegin(), numbers.cend()).size(), numbers.size());

    const QStringList types = UrlFactory::getProviderTypes();
    for (const QString& type : types) {
        QVERIFY2(permanentIds.contains(type), qPrintable(type));
        const int cacheId = UrlFactory::cacheIdFromProviderType(type);
        QCOMPARE(cacheId, permanentIds.value(type));
        // The tile cache deletes the tiles of a retired id every time it opens
        QVERIFY2(std::ranges::find(UrlFactory::kRetiredCacheIds, cacheId) == UrlFactory::kRetiredCacheIds.end(), qPrintable(type));
    }
}

void UrlFactoryTest::_testProviderTypeFromCacheIdRoundtrip()
{
    const QStringList types = UrlFactory::getProviderTypes();
    for (const auto& type : types) {
        const int cacheId = UrlFactory::cacheIdFromProviderType(type);
        QVERIFY2(cacheId > 0, qPrintable(QStringLiteral("Bad cache id for: %1").arg(type)));
        const QString recovered = UrlFactory::providerTypeFromCacheId(cacheId);
        QCOMPARE(recovered, type);
    }
}

void UrlFactoryTest::_testCacheIdFromInvalidType()
{
    QCOMPARE(UrlFactory::cacheIdFromProviderType(QString()), -1);

    expectLogMessage("MapTiles.QGCMapUrlEngine", QtWarningMsg, QRegularExpression("provider not found for type:"));
    QCOMPARE(UrlFactory::cacheIdFromProviderType(QStringLiteral("Nonexistent")), -1);
    verifyExpectedLogMessage();
}

void UrlFactoryTest::_testProviderTypeFromInvalidCacheId()
{
    expectLogMessage("MapTiles.QGCMapUrlEngine", QtWarningMsg, QRegularExpression("provider not found from cache id:"));
    QVERIFY(UrlFactory::providerTypeFromCacheId(0).isEmpty());
    verifyExpectedLogMessage();

    QVERIFY(UrlFactory::providerTypeFromCacheId(-1).isEmpty());
}

// --- Tile download request ---

void UrlFactoryTest::_testNetworkRequestIsForTheTileOfItsProvider()
{
    const int id = UrlFactory::getMapIdFromProviderType(kBingRoad);
    const SharedMapProvider provider = UrlFactory::getMapProviderFromMapId(id);
    QVERIFY(provider);

    const QNetworkRequest request = UrlFactory::getNetworkRequest(id, 301, 385, 10);
    QVERIFY(request.url().isValid());
    QCOMPARE(request.url(), UrlFactory::getTileURL(id, 301, 385, 10));
    QCOMPARE(request.rawHeader("Referer"), provider->getReferrer().toUtf8());
    QVERIFY(!request.header(QNetworkRequest::UserAgentHeader).toString().isEmpty());
}

void UrlFactoryTest::_testNetworkRequestOfUnknownMapIdHasNoUrl()
{
    QVERIFY(UrlFactory::getNetworkRequest(-1, 301, 385, 10).url().isEmpty());
}

// --- Tile hash encode/decode ---

void UrlFactoryTest::_testGetTileHashFormat()
{
    const QString hash = UrlFactory::getTileHash(kBingRoad, 100, 200, 5);
    // Format: "%010d%08d%08d%03d" = 10+8+8+3 = 29 chars
    QCOMPARE(hash.length(), 29);
}

void UrlFactoryTest::_testGetTileHashUnknownType()
{
    // No hash rather than one of cache id -1, which the tiles of every unknown provider would share
    expectLogMessage("MapTiles.QGCMapUrlEngine", QtWarningMsg, QRegularExpression("provider not found for type:"));
    QVERIFY(UrlFactory::getTileHash(QStringLiteral("Nonexistent"), 100, 200, 5).isEmpty());
    verifyExpectedLogMessage();
}

void UrlFactoryTest::_testTileHashToTypeRoundtrip()
{
    const QStringList types = UrlFactory::getProviderTypes();
    for (const auto& type : types) {
        const QString hash = UrlFactory::getTileHash(type, 42, 99, 7, QStringLiteral("-0a1b2c3d"));
        const QString recovered = UrlFactory::tileHashToType(hash);
        QCOMPARE(recovered, type);
    }
}

void UrlFactoryTest::_testTileHashToTypeInvalid()
{
    expectLogMessage("MapTiles.QGCMapUrlEngine", QtWarningMsg, QRegularExpression("provider not found from cache id:"));
    QVERIFY(UrlFactory::tileHashToType(QStringLiteral("garbage")).isEmpty());
    verifyExpectedLogMessage();
}

// --- Image format via facade ---

void UrlFactoryTest::_testGetImageFormatByType()
{
    const QByteArray png(
        "\x89\x50\x4E\x47\x0D\x0A\x1A\x0A"
        "data",
        12);
    QCOMPARE(UrlFactory::getImageFormat(kBingRoad, png), QStringLiteral("png"));
}

void UrlFactoryTest::_testGetImageFormatByMapId()
{
    const int id = UrlFactory::getMapIdFromProviderType(kBingRoad);
    const QByteArray jpeg(
        "\xFF\xD8\xFF\xE0"
        "data",
        8);
    QCOMPARE(UrlFactory::getImageFormat(id, jpeg), QStringLiteral("jpg"));
}

void UrlFactoryTest::_testGetImageFormatInvalidInputs()
{
    const QByteArray png("\x89\x50\x4E\x47\x0D\x0A\x1A\x0A", 8);
    QVERIFY(UrlFactory::getImageFormat(QString(), png).isEmpty());
    QVERIFY(UrlFactory::getImageFormat(-1, png).isEmpty());
}

void UrlFactoryTest::_testGetTileURLByType()
{
    const QUrl url = UrlFactory::getTileURL(kBingRoad, 301, 385, 10);
    QVERIFY(url.isValid());
    QVERIFY(!url.isEmpty());
    QVERIFY(url.scheme().startsWith(QStringLiteral("http")));
}

void UrlFactoryTest::_testGetTileURLByMapId()
{
    const int id = UrlFactory::getMapIdFromProviderType(kBingRoad);
    QVERIFY(id > 0);
    const QUrl url = UrlFactory::getTileURL(id, 301, 385, 10);
    QVERIFY(url.isValid());
    QVERIFY(!url.isEmpty());
    QVERIFY(url.scheme().startsWith(QStringLiteral("http")));
}

void UrlFactoryTest::_testGetTileURLInvalidInputs()
{
    QVERIFY(UrlFactory::getTileURL(QString(), 0, 0, 1).isEmpty());
    QVERIFY(UrlFactory::getTileURL(-1, 0, 0, 1).isEmpty());
}

// --- averageSizeForType ---

void UrlFactoryTest::_testAverageSizeForKnownProviders()
{
    QCOMPARE(UrlFactory::averageSizeForType(kBingRoad), static_cast<quint32>(1297));
    QCOMPARE(UrlFactory::averageSizeForType(kBingSatellite), static_cast<quint32>(19597));
}

void UrlFactoryTest::_testAverageSizeForInvalidType()
{
    expectLogMessage("MapTiles.QGCMapUrlEngine", QtWarningMsg, QRegularExpression("type not found:"));
    QCOMPARE(UrlFactory::averageSizeForType(QStringLiteral("Nonexistent")), QGC_AVERAGE_TILE_SIZE);
    verifyExpectedLogMessage();
}

// --- isElevation ---

void UrlFactoryTest::_testIsElevationTrue()
{
    const int id = UrlFactory::getMapIdFromProviderType(kQGCTerrain);
    QVERIFY(UrlFactory::isElevation(id));
}

void UrlFactoryTest::_testIsElevationFalse()
{
    const int id = UrlFactory::getMapIdFromProviderType(kBingRoad);
    QVERIFY(!UrlFactory::isElevation(id));
    QVERIFY(!UrlFactory::isElevation(-1));
}

// --- Coordinate conversion via facade ---

void UrlFactoryTest::_testLong2tileXDelegates()
{
    // NYC at z=10
    QCOMPARE(UrlFactory::long2tileX(kBingRoad, -73.9857, 10), 301);
}

void UrlFactoryTest::_testLat2tileYDelegates()
{
    // NYC at z=10
    QCOMPARE(UrlFactory::lat2tileY(kBingRoad, 40.7128, 10), 385);
}

void UrlFactoryTest::_testCoordConversionInvalidType()
{
    QCOMPARE(UrlFactory::long2tileX(QString(), -73.9857, 10), 0);
    QCOMPARE(UrlFactory::lat2tileY(QString(), 40.7128, 10), 0);
}

// --- QGC terrain pyramid ---

void UrlFactoryTest::_testQGCTerrainProvider()
{
    auto provider = UrlFactory::getMapProviderFromProviderType(kQGCTerrain);
    QVERIFY(provider != nullptr);
    QVERIFY(provider->isElevationProvider());

    QCOMPARE(UrlFactory::getTileURL(kQGCTerrain, 1308, 2865, 13).toString(), QStringLiteral("https://terrain.assets.qgroundcontrol.com/terrarium/13/1308/2865.png"));
}

// --- getTileCount ---

void UrlFactoryTest::_testGetTileCountValid()
{
    // z=1 full world via Bing Road
    const auto set = UrlFactory::getTileCount(1, -179.9, 85.0, 179.9, -85.0, kBingRoad);
    QVERIFY(set.tileCount > 0);
    QCOMPARE(set.tileCount, static_cast<quint64>(4));
}

void UrlFactoryTest::_testGetTileCountOfMapWithoutServer()
{
    // It has no tiles to download
    const auto set = UrlFactory::getTileCount(10, -73.0, 41.0, -72.0, 40.0, QStringLiteral("MBTiles Imported"));
    QCOMPARE(set.tileCount, static_cast<quint64>(0));
}

void UrlFactoryTest::_testGetTileCountInvalidType()
{
    const auto set = UrlFactory::getTileCount(10, -73.0, 41.0, -72.0, 40.0, QString());
    QCOMPARE(set.tileCount, static_cast<quint64>(0));
    QCOMPARE(set.tileSize, static_cast<quint64>(0));
}

void UrlFactoryTest::_testGetTileCountZoomClamped()
{
    // Zoom 0 is the one tile of the whole world, wherever the area is. Counted as zoom 1, an area
    // east of Greenwich or south of the equator gave tile 1 of a zoom that only has tile 0.
    const auto setZero = UrlFactory::getTileCount(0, 100.0, -10.0, 110.0, -20.0, QStringLiteral("QGC Terrain"));
    QCOMPARE(setZero.tileCount, static_cast<quint64>(1));
    QCOMPARE(setZero.tileX0, 0);
    QCOMPARE(setZero.tileX1, 0);
    QCOMPARE(setZero.tileY0, 0);
    QCOMPARE(setZero.tileY1, 0);

    // A zoom below 0 is clamped to it
    const auto setLow = UrlFactory::getTileCount(-1, -179.9, 85.0, 179.9, -85.0, kBingRoad);
    QCOMPARE(setLow.tileCount, static_cast<quint64>(1));

    // zoom=99 should be clamped to 23
    const auto setHigh = UrlFactory::getTileCount(99, 0.0, 0.001, 0.001, 0.0, kBingRoad);
    const auto set23 = UrlFactory::getTileCount(23, 0.0, 0.001, 0.001, 0.0, kBingRoad);
    QCOMPARE(setHigh.tileCount, set23.tileCount);
}

// --- Provider lookup ---

void UrlFactoryTest::_testGetMapProviderValid()
{
    const int id = UrlFactory::getMapIdFromProviderType(kBingRoad);
    auto provider = UrlFactory::getMapProviderFromMapId(id);
    QVERIFY(provider != nullptr);
    QCOMPARE(provider->getMapName(), kBingRoad);

    auto byType = UrlFactory::getMapProviderFromProviderType(kBingRoad);
    QVERIFY(byType != nullptr);
    QCOMPARE(byType->getMapName(), kBingRoad);
}

void UrlFactoryTest::_testGetMapProviderInvalid()
{
    QVERIFY(UrlFactory::getMapProviderFromMapId(-1) == nullptr);
    QVERIFY(UrlFactory::getMapProviderFromProviderType(QString()) == nullptr);
    expectLogMessage("MapTiles.QGCMapUrlEngine", QtWarningMsg, QRegularExpression("type not found:"));
    QVERIFY(UrlFactory::getMapProviderFromProviderType(QStringLiteral("Nonexistent")) == nullptr);
    verifyExpectedLogMessage();
}

UT_REGISTER_TEST(UrlFactoryTest)
