#include "UnitTestTileGenerator.h"

#include <array>
#include <utility>

#include <QtCore/QAtomicInt>
#include <QtCore/QBuffer>
#include <QtCore/QFile>
#include <QtCore/QString>
#include <QtCore/QTemporaryDir>
#include <QtGui/QImage>
#include <QtPositioning/QGeoCoordinate>

#include "BaseClasses/TerrainTest.h"
#include "ElevationMapProvider.h"
#include "QGCCacheTile.h"
#include "QGCLoggingCategory.h"
#include "QGCMapEngine.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "QGCTileCacheWorker.h"
#include "TileMath.h"
#include "UnitTest.h"

QGC_LOGGING_CATEGORY(UnitTestTileGeneratorLog, "Test.UnitTestTileGenerator")

void QGCCacheWorker::setUnitTestTileGenerator(std::function<QGCCacheTile*(const QString& hash)> generator)
{
    _unitTestTileGenerator = std::move(generator);
}

namespace {

// Set from the test thread, consumed on the cache worker thread
QAtomicInt s_forcedMissCount;

/// Resolves the provider type from a tile hash without tripping UrlFactory's
/// "not found" warnings on garbage hashes.
QString _providerTypeFromHash(const QString& hash)
{
    // Hash layout: provider cache id, x, y, zoom (see UrlFactory::getTileHash)
    if (hash.size() != (UrlFactory::kHashCacheIdDigits + (2 * UrlFactory::kHashXYDigits) + UrlFactory::kHashZoomDigits)) {
        return QString();
    }

    bool ok = false;
    const int providerId = hash.left(UrlFactory::kHashCacheIdDigits).toInt(&ok);
    if (!ok) {
        return QString();
    }

    for (const QString& type : UrlFactory::getProviderTypes()) {
        if (UrlFactory::cacheIdFromProviderType(type) == providerId) {
            return type;
        }
    }

    return QString();
}

/// Builds a terrarium-encoded PNG for the given slippy tile, sampling
/// UnitTestTerrainData heights at pixel centers (256x256, zooms as requested).
QByteArray _syntheticTerrariumTileData(int x, int y, int zoom)
{
    constexpr int kSize = 256;
    const QPointF minCorner = TileMath::tileMinCorner({x, y, zoom});
    const double span = TileMath::tileSpanAtZoom(zoom);

    // World x maps to longitude alone and y to latitude alone
    std::array<double, kSize> longitudes;
    for (int col = 0; col < kSize; col++) {
        longitudes[col] = TileMath::worldToGeo(QPointF(minCorner.x() + span * ((col + 0.5) / kSize), minCorner.y())).longitude();
    }

    QImage image(kSize, kSize, QImage::Format_RGB888);
    for (int row = 0; row < kSize; row++) {
        // Slippy row 0 is the tile's north edge; world y grows north
        const double worldY = minCorner.y() + span * (1.0 - ((row + 0.5) / kSize));
        const double latitude = TileMath::worldToGeo(QPointF(minCorner.x(), worldY)).latitude();
        uchar* line = image.scanLine(row);
        for (int col = 0; col < kSize; col++) {
            const double height = UnitTestTerrainData::heightAt(QGeoCoordinate(latitude, longitudes[col]));
            // Terrarium: height = (R*256 + G + B/256) - 32768, i.e. 1/256 m quanta,
            // clamped to the 24-bit representable range
            const qint64 q = qBound(Q_INT64_C(0), qRound64((height + 32768.0) * 256.0), Q_INT64_C(0xFFFFFF));
            line[col * 3] = static_cast<uchar>((q >> 16) & 0xFF);
            line[(col * 3) + 1] = static_cast<uchar>((q >> 8) & 0xFF);
            line[(col * 3) + 2] = static_cast<uchar>(q & 0xFF);
        }
    }

    QByteArray data;
    QBuffer buffer(&data);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG", 100 /* uncompressed */)) {
        qFatal("UnitTestTileGenerator: failed to encode synthetic terrarium tile PNG");
    }
    return data;
}

/// The published terrain tile bundled with the tests, empty for a tile which isn't
QByteArray _publishedTerrariumTileData(int x, int y, int zoom)
{
    QFile file(QStringLiteral(":/unittest/TerrainTile_%1_%2_%3.png").arg(zoom).arg(x).arg(y));
    return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
}

}  // namespace

namespace UnitTestTileGenerator {

QGCCacheTile* generateTile(const QString& hash)
{
    if (s_forcedMissCount.loadAcquire() > 0) {
        s_forcedMissCount.deref();  // simulated cache miss: the fetch task takes its error path
        return nullptr;
    }

    const QString type = _providerTypeFromHash(hash);
    if (type.isEmpty()) {
        return nullptr;
    }

    if (UrlFactory::getElevationProviderTypes().contains(type)) {
        // The provider prefix already validated as numeric, so unparsable x/y can only
        // mean corrupt hash construction upstream — warn so strict-mode tests fail.
        bool okX = false;
        bool okY = false;
        bool okZoom = false;
        const int xStart = UrlFactory::kHashCacheIdDigits;
        const int yStart = xStart + UrlFactory::kHashXYDigits;
        const int zoomStart = yStart + UrlFactory::kHashXYDigits;
        const int x = hash.mid(xStart, UrlFactory::kHashXYDigits).toInt(&okX);
        const int y = hash.mid(yStart, UrlFactory::kHashXYDigits).toInt(&okY);
        const int zoom = hash.mid(zoomStart, UrlFactory::kHashZoomDigits).toInt(&okZoom);
        if (!okX || !okY || !okZoom) {
            qCWarning(UnitTestTileGeneratorLog) << "Internal error: unparsable x/y/zoom in tile hash" << hash;
            return nullptr;
        }
        const QByteArray published = _publishedTerrariumTileData(x, y, zoom);
        return new QGCCacheTile(hash, published.isEmpty() ? _syntheticTerrariumTileData(x, y, zoom) : published, QStringLiteral("png"), type);
    }

    return new QGCCacheTile(hash, syntheticImageTileData(), QStringLiteral("png"), type);
}

QByteArray syntheticImageTileData()
{
    static const QByteArray placeholderImage = []() {
        QFile file(QStringLiteral(":/unittest/notile.png"));
        if (!file.open(QFile::ReadOnly)) {
            qFatal("UnitTestTileGenerator: failed to open placeholder tile %s: %s", qPrintable(file.fileName()), qPrintable(file.errorString()));
        }
        return file.readAll();
    }();
    return placeholderImage;
}

bool waitForTileCache()
{
    // The cache runs its tasks in order: when it answers this one, it has answered the others
    bool answered = false;
    QObject receiver;
    QGCGetTileDownloadListTask* const task = new QGCGetTileDownloadListTask(UINT64_MAX, 1);
    (void) QObject::connect(task, &QGCGetTileDownloadListTask::tileListFetched, &receiver, [&answered](const QQueue<QGCTile*>& tiles) {
        qDeleteAll(tiles);
        answered = true;
    });
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();  // addTask leaves a task it could not queue with the caller
        return false;
    }
    return UnitTest::waitForCondition([&answered]() { return answered; }, TestTimeout::mediumMs(), QStringLiteral("tile cache answered"));
}

void setForcedMissCount(int count)
{
    s_forcedMissCount.storeRelease(count);
}

QByteArray syntheticTerrariumTileData(int x, int y, int zoom)
{
    return _syntheticTerrariumTileData(x, y, zoom);
}

void install()
{
    QGCCacheWorker::setUnitTestTileGenerator(&generateTile);
}

void initMapEngine()
{
    // The map engine (tile cache worker) is normally initialized when the first QML
    // map is created. Tests query terrain without a map, so initialize it here with
    // a fresh, per-process temp database: every fetch misses and is served by the
    // generator. QTemporaryDir gives each parallel ctest process its own database
    // and cleans up at exit.
    static QTemporaryDir tempDir;
    if (!tempDir.isValid()) {
        qFatal("UnitTestTileGenerator: failed to create temp dir for tile cache db: %s", qPrintable(tempDir.errorString()));
    }
    getQGCMapEngine()->init(tempDir.filePath(QStringLiteral("qgc_unit_test_tile_cache.db")));
}

void shutdownMapEngine()
{
    getQGCMapEngine()->shutdown();
}

}  // namespace UnitTestTileGenerator
