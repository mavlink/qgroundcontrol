#include "TileImageSourceTest.h"

#include <QtCore/QBuffer>
#include <QtCore/QFile>
#include <QtCore/QScopeGuard>
#include <QtGui/QImage>
#include <QtTest/QSignalSpy>

#include "Fixtures/CannedNetwork.h"
#include "ManualScheduler.h"
#include "QGCMapEngine.h"
#include "QGCMapUrlEngine.h"
#include "TileImageSource.h"
#include "TileMath.h"
#include "TileServerPauses.h"
#include "UnitTestTileGenerator.h"

namespace {

// Any registered map provider works: the unit-test tile generator serves a
// deterministic placeholder image on every cache miss, so no network is hit
QString mapType()
{
    const QStringList elevationTypes = UrlFactory::getElevationProviderTypes();
    for (const QString& type : UrlFactory::getProviderTypes()) {
        if (!elevationTypes.contains(type)) {
            return type;
        }
    }
    return QString();
}

const TileMath::TileKey kKey{4302, 2867, 13};  // Zurich area

/// Any decodable image works as a network tile body
QByteArray pngBody()
{
    QImage image(32, 32, QImage::Format_RGB32);
    image.fill(Qt::darkGreen);
    QByteArray data;
    QBuffer buffer(&data);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) {
        return QByteArray();
    }
    return data;
}

/// What Bing serves, instead of an HTTP error, for a tile it has no imagery of
QByteArray bingNoTileBody()
{
    QFile file(QStringLiteral(":/res/BingNoTileBytes.dat"));
    return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
}

/// A tile image with a different color in each quarter
QByteArray quarteredPngBody()
{
    QImage image(64, 64, QImage::Format_RGB32);
    const QColor colors[2][2] = {{Qt::red, Qt::green}, {Qt::blue, Qt::yellow}};
    for (int y = 0; y < image.height(); y++) {
        for (int x = 0; x < image.width(); x++) {
            image.setPixelColor(x, y, colors[y / 32][x / 32]);
        }
    }
    QByteArray data;
    QBuffer buffer(&data);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) {
        return QByteArray();
    }
    return data;
}

}  // namespace

void TileImageSourceTest::_tileDelivered()
{
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");

    TileImageSource source(type);
    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);
    QSignalSpy failedSpy(&source, &TileImageSource::tileImageFailed);

    const int requestId = source.requestTileImage(kKey);
    QCOMPARE_GT(requestId, 0);
    QCOMPARE(source.pendingCount(), 1);

    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(failedSpy.count(), 0);
    QCOMPARE(source.pendingCount(), 0);

    QCOMPARE(readySpy.first().at(0).toInt(), requestId);
    const QImage image = readySpy.first().at(1).value<QImage>();
    QVERIFY(!image.isNull());
    QCOMPARE_GT(image.width(), 0);
}

void TileImageSourceTest::_cancelledRequestSilent()
{
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");

    TileImageSource source(type);
    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);
    QSignalSpy failedSpy(&source, &TileImageSource::tileImageFailed);

    const int cancelledId = source.requestTileImage(kKey);
    source.cancelRequest(cancelledId);
    QCOMPARE(source.pendingCount(), 0);

    // The cache worker runs tasks in order: once this later request delivers,
    // the cancelled one has already run its course without signalling
    const int sentinelId = source.requestTileImage(TileMath::TileKey{kKey.x + 1, kKey.y, kKey.zoom});
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(readySpy.first().at(0).toInt(), sentinelId);
    QCOMPARE(failedSpy.count(), 0);
}

void TileImageSourceTest::_multipleRequestsIndependent()
{
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");

    TileImageSource source(type);
    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);

    const int first = source.requestTileImage(kKey);
    const int second = source.requestTileImage(TileMath::TileKey{kKey.x + 1, kKey.y, kKey.zoom});
    QCOMPARE_NE(first, second);

    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 2, TestTimeout::mediumMs());

    QSet<int> deliveredIds;
    for (const QList<QVariant>& args : readySpy) {
        deliveredIds.insert(args.at(0).toInt());
    }
    QCOMPARE(deliveredIds, (QSet<int>{first, second}));
}

void TileImageSourceTest::_unknownProviderFails()
{
    // Both the provider lookup and the source itself deliberately warn once at construction
    expectLogMessage("MapTiles.QGCMapUrlEngine", QtWarningMsg, QRegularExpression(QStringLiteral("type not found: \"No Such Provider\"")));
    expectLogMessage("GeoMap.TileImageSource", QtWarningMsg, QRegularExpression(QStringLiteral("unknown map type")));
    TileImageSource source(QStringLiteral("No Such Provider"));
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();

    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);
    QSignalSpy failedSpy(&source, &TileImageSource::tileImageFailed);

    const int requestId = source.requestTileImage(kKey);
    QCOMPARE_GT(requestId, 0);
    QCOMPARE(source.pendingCount(), 1);  // failure is still delivered asynchronously

    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(failedSpy.first().at(0).toInt(), requestId);
    QCOMPARE(readySpy.count(), 0);
    QCOMPARE(source.pendingCount(), 0);
}

void TileImageSourceTest::_networkFallbackDeliversAndCaches()
{
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");
    const TileMath::TileKey key{kKey.x + 10, kKey.y, kKey.zoom};  // unique: write-back caches this tile

    CannedNetworkAccessManager nam;
    nam.body = pngBody();
    QVERIFY(!nam.body.isEmpty());
    TileImageSource source(type, nullptr, &nam);
    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);
    QSignalSpy failedSpy(&source, &TileImageSource::tileImageFailed);

    // Two forced generator misses: the first request must fall back to the
    // network; the second must be served by the write-back cached tile (the
    // DB hit precedes the generator, so the second miss stays unconsumed)
    UnitTestTileGenerator::setForcedMissCount(2);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    source.requestTileImage(key);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 1);
    QVERIFY(!readySpy.first().at(1).value<QImage>().isNull());

    source.requestTileImage(key);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 2, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 1);  // cached by write-back: no second network fetch
    QVERIFY(failedSpy.isEmpty());
}

void TileImageSourceTest::_networkErrorFails_data()
{
    QTest::addColumn<int>("networkError");
    QTest::addColumn<int>("httpStatus");
    QTest::addColumn<bool>("forGood");  // the consumer does not ask again

    QTest::newRow("no connection") << static_cast<int>(QNetworkReply::ConnectionRefusedError) << 0 << false;
    QTest::newRow("server error") << static_cast<int>(QNetworkReply::InternalServerError) << 500 << false;
    QTest::newRow("access refused") << static_cast<int>(QNetworkReply::ContentAccessDenied) << 403 << true;
}

void TileImageSourceTest::_networkErrorFails()
{
    QFETCH(int, networkError);
    QFETCH(int, httpStatus);
    QFETCH(bool, forGood);

    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");
    const TileMath::TileKey key{kKey.x + 11, kKey.y, kKey.zoom};

    CannedNetworkAccessManager nam;
    nam.answers = {CannedAnswer{.error = static_cast<QNetworkReply::NetworkError>(networkError), .httpStatus = httpStatus}};
    TileImageSource source(type, nullptr, &nam);
    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);
    QSignalSpy failedSpy(&source, &TileImageSource::tileImageFailed);

    UnitTestTileGenerator::setForcedMissCount(1);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    // Fetch failures must be visible without logging configuration
    expectLogMessage("GeoMap.TileImageSource", QtWarningMsg, QRegularExpression(QStringLiteral("network error")));
    const int requestId = source.requestTileImage(key);
    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(failedSpy.first().at(0).toInt(), requestId);
    QCOMPARE(failedSpy.first().at(1).toBool(), forGood);
    QCOMPARE(nam.requestCount, 1);
    QVERIFY(readySpy.isEmpty());
}

void TileImageSourceTest::_fetchesWaitWhileTheServerWantsNoRequests()
{
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");

    ManualScheduler scheduler;
    TileServerPauses pauses(&scheduler);
    TileServerPauses::setInstanceForTest(&pauses);
    const auto restorePauses = qScopeGuard([] { TileServerPauses::setInstanceForTest(nullptr); });

    CannedNetworkAccessManager nam;
    nam.body = pngBody();
    nam.answers = {CannedAnswer{.error = QNetworkReply::UnknownContentError, .httpStatus = 429, .retryAfter = QByteArrayLiteral("5")}};
    TileImageSource source(type, nullptr, &nam);
    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);
    QSignalSpy failedSpy(&source, &TileImageSource::tileImageFailed);

    UnitTestTileGenerator::setForcedMissCount(3);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    expectLogMessage("MapTiles.TileServerPauses", QtWarningMsg, QRegularExpression(QStringLiteral("asked to wait")));
    const int refused = source.requestTileImage(TileMath::TileKey{kKey.x + 20, kKey.y, kKey.zoom});
    QTRY_VERIFY_WITH_TIMEOUT(pauses.paused(type), 5000);
    verifyExpectedLogMessage();

    // Two more tiles come into view, and one of them leaves it again
    const int cancelled = source.requestTileImage(TileMath::TileKey{kKey.x + 21, kKey.y, kKey.zoom});
    const int waiting = source.requestTileImage(TileMath::TileKey{kKey.x + 22, kKey.y, kKey.zoom});
    QVERIFY(UnitTestTileGenerator::waitForTileCache());
    source.cancelRequest(cancelled);
    QCOMPARE(nam.requestCount, 1);
    QCOMPARE(source.pendingCount(), 2);
    QVERIFY(failedSpy.isEmpty());

    // The refused tile is asked for again first, and the cancelled one takes no turn
    QVERIFY(scheduler.advanceBy(std::chrono::seconds{5}));
    QCOMPARE(nam.requestCount, 2);
    QVERIFY(scheduler.advanceBy(TileServerPauses::kReleaseInterval));
    QCOMPARE(nam.requestCount, 3);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 2, 5000);
    QCOMPARE(readySpy.at(0).at(0).toInt(), refused);
    QCOMPARE(readySpy.at(1).at(0).toInt(), waiting);
    QVERIFY(failedSpy.isEmpty());
}

void TileImageSourceTest::_networkEmptyBodyFails()
{
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");
    const TileMath::TileKey key{kKey.x + 12, kKey.y, kKey.zoom};

    CannedNetworkAccessManager nam;
    nam.answers = {CannedAnswer{}};  // NoError with an empty body: HTTP success carrying nothing
    TileImageSource source(type, nullptr, &nam);
    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);
    QSignalSpy failedSpy(&source, &TileImageSource::tileImageFailed);

    UnitTestTileGenerator::setForcedMissCount(1);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    expectLogMessage("GeoMap.TileImageSource", QtWarningMsg, QRegularExpression(QStringLiteral("empty body")));
    const int requestId = source.requestTileImage(key);
    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(failedSpy.first().at(0).toInt(), requestId);
    QVERIFY(readySpy.isEmpty());
}

void TileImageSourceTest::_networkGarbageBodyFailsAndNotCached()
{
    // An HTTP-200 non-image body (e.g. an error page) must fail the request
    // and must NOT be written back to the cache — a cached invalid tile would
    // fail every retry from then on
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");
    const TileMath::TileKey key{kKey.x + 13, kKey.y, kKey.zoom};

    CannedNetworkAccessManager nam;
    nam.body = QByteArrayLiteral("this is not an image");
    TileImageSource source(type, nullptr, &nam);
    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);
    QSignalSpy failedSpy(&source, &TileImageSource::tileImageFailed);

    UnitTestTileGenerator::setForcedMissCount(2);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    expectLogMessage("GeoMap.TileImageSource", QtWarningMsg, QRegularExpression(QStringLiteral("failed to decode")));
    source.requestTileImage(key);
    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(nam.requestCount, 1);

    // Garbage was not cached: the retry misses again and re-fetches, this
    // time getting a valid image
    nam.body = pngBody();
    source.requestTileImage(key);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 2);
}

void TileImageSourceTest::_tileWithoutImageryShowsCoarserTile_data()
{
    // Each row has tiles of its own, which the cache keeps
    QTest::addColumn<int>("tileX");
    QTest::addColumn<bool>("notFound");  // HTTP 404, in place of the placeholder image that Bing serves
    QTest::addColumn<bool>("coarserImagery");
    QTest::newRow("placeholder, a coarser tile has imagery") << 4321 << false << true;
    QTest::newRow("placeholder, no coarser tile has imagery either") << 4341 << false << false;
    QTest::newRow("not found, a coarser tile has imagery") << 4361 << true << true;
    QTest::newRow("not found, no coarser tile has imagery either") << 4381 << true << false;
}

void TileImageSourceTest::_tileWithoutImageryShowsCoarserTile()
{
    QFETCH(int, tileX);
    QFETCH(bool, notFound);
    QFETCH(bool, coarserImagery);

    // Bing serves a placeholder image instead of an HTTP error where it has
    // no imagery: it decodes fine, but delivering or caching it would drape
    // it onto patches
    const QByteArray placeholder = bingNoTileBody();
    QVERIFY(!placeholder.isEmpty());
    const CannedAnswer noImagery = notFound ? CannedAnswer{.error = QNetworkReply::ContentNotFoundError, .httpStatus = 404} : CannedAnswer{.body = placeholder};

    // The north-east quarter of its parent
    const TileMath::TileKey key{tileX, 2866, 13};
    CannedNetworkAccessManager nam;
    if (coarserImagery) {
        nam.answers = {noImagery, CannedAnswer{.body = quarteredPngBody()}};
    } else {
        nam.answers = QList<CannedAnswer>(TileImageSource::kMaxCoarserTileLevels + 1, noImagery);
    }
    TileImageSource source(QStringLiteral("Bing Hybrid"), nullptr, &nam);
    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);
    QSignalSpy failedSpy(&source, &TileImageSource::tileImageFailed);

    // Every cache lookup misses, so each tile is asked of the network
    UnitTestTileGenerator::setForcedMissCount(100);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    if (coarserImagery) {
        const int requestId = source.requestTileImage(key);
        QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
        QCOMPARE(readySpy.first().at(0).toInt(), requestId);
        QCOMPARE(nam.requestCount, 2);
        // The part of the coarser tile that the tile covers
        const QImage image = readySpy.first().at(1).value<QImage>();
        QCOMPARE(image.size(), QSize(32, 32));
        QCOMPARE(image.pixelColor(0, 0), QColor(Qt::green));
        QCOMPARE(image.pixelColor(31, 31), QColor(Qt::green));
        QVERIFY(failedSpy.isEmpty());

        // The tile is known to have no imagery: asked for again, only the coarser one is fetched
        source.requestTileImage(key);
        QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 2, TestTimeout::mediumMs());
        QCOMPARE(nam.requestCount, 2);  // the coarser tile was cached
        return;
    }

    expectLogMessage("GeoMap.TileImageSource", QtWarningMsg, QRegularExpression(QStringLiteral("no imagery")));
    source.requestTileImage(key);
    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(failedSpy.first().at(1).toBool(), true);
    QCOMPARE(nam.requestCount, TileImageSource::kMaxCoarserTileLevels + 1);
    QVERIFY(readySpy.isEmpty());

    // All of them are known to have no imagery: asked for again, the tile fails without another fetch
    source.requestTileImage(key);
    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 2, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, TileImageSource::kMaxCoarserTileLevels + 1);
    QVERIFY(readySpy.isEmpty());
}

void TileImageSourceTest::_mapWithoutServerShowsOnlyItsCachedTiles_data()
{
    QTest::addColumn<int>("levelsPastTheFile");
    QTest::newRow("one level past the file") << 1;
    QTest::newRow("further past it than a map with a server goes") << (TileImageSource::kMaxCoarserTileLevels + 3);
}

void TileImageSourceTest::_mapWithoutServerShowsOnlyItsCachedTiles()
{
    QFETCH(int, levelsPastTheFile);

    const QString type = QStringLiteral("MBTiles Imported");
    CannedNetworkAccessManager nam;
    TileImageSource source(type, nullptr, &nam);
    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);
    QSignalSpy failedSpy(&source, &TileImageSource::tileImageFailed);
    UnitTestTileGenerator::setForcedMissCount(100);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    // Past the deepest tiles of the file, a tile shows its part of the one it is within: here its north-east corner
    const TileMath::TileKey deepest{2660, 1433, 12};
    QGCMapEngine::cacheTile(type, deepest.x, deepest.y, deepest.zoom, quarteredPngBody(), QStringLiteral("png"));
    source.requestTileImage(TileMath::TileKey{((deepest.x + 1) << levelsPastTheFile) - 1, deepest.y << levelsPastTheFile, deepest.zoom + levelsPastTheFile});
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, 5000);
    QCOMPARE(readySpy.first().at(1).value<QImage>().pixelColor(0, 0), QColor(Qt::green));

    // Outside the file: nothing to warn of, and nothing to ask for again
    source.requestTileImage(TileMath::TileKey{321, 2866, 13});
    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 1, 5000);
    QCOMPARE(failedSpy.first().at(1).toBool(), true);
    QCOMPARE(nam.requestCount, 0);
}

void TileImageSourceTest::_imageWithinStaysInsideTheImage()
{
    // An image of fewer pixels than the tiles within it at this depth, as a tile shown from a far coarser one has:
    // the last tile's part starts past the last pixel when rounded, and is that pixel
    QImage image(8, 8, QImage::Format_RGB32);
    image.fill(Qt::blue);
    image.setPixelColor(7, 7, Qt::red);
    const TileMath::TileKey imageKey{3, 5, 6};
    const TileMath::TileKey lastTileWithin{(3 << 4) + 15, (5 << 4) + 15, 10};

    const QImage part = TileImageSource::imageWithin(image, imageKey, lastTileWithin);
    QCOMPARE(part.size(), QSize(1, 1));
    QCOMPARE(part.pixelColor(0, 0), QColor(Qt::red));

    const QImage firstPart = TileImageSource::imageWithin(image, imageKey, TileMath::TileKey{3 << 4, 5 << 4, 10});
    QCOMPARE(firstPart.pixelColor(0, 0), QColor(Qt::blue));
}

void TileImageSourceTest::_tilesWithoutImageryAreForgottenBeyondLimit()
{
    const QByteArray placeholder = bingNoTileBody();
    QVERIFY(!placeholder.isEmpty());

    // Three tiles without imagery, each within a coarser tile of its own that has some
    const QList<TileMath::TileKey> keys = {{4401, 2860, 13}, {4403, 2860, 13}, {4405, 2860, 13}};
    CannedNetworkAccessManager nam;
    nam.body = placeholder;
    for (qsizetype i = 0; i < keys.size(); i++) {
        nam.answers.append(CannedAnswer{.body = placeholder});
        nam.answers.append(CannedAnswer{.body = quarteredPngBody()});
    }
    TileImageSource source(QStringLiteral("Bing Hybrid"), nullptr, &nam);
    source.setMaxTilesWithoutImagery(2);
    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);
    QSignalSpy failedSpy(&source, &TileImageSource::tileImageFailed);

    UnitTestTileGenerator::setForcedMissCount(100);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    for (qsizetype i = 0; i < keys.size(); i++) {
        source.requestTileImage(keys[i]);
        QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), i + 1, TestTimeout::mediumMs());
    }
    QCOMPARE(nam.requestCount, 6);

    // The last tile is remembered: only its coarser tile is looked up, and that one was cached
    source.requestTileImage(keys.last());
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 4, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 6);

    // The third tile was one more than are remembered, which forgot the first: it is asked for once more
    source.requestTileImage(keys.first());
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 5, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 7);
    QVERIFY(failedSpy.isEmpty());
}

void TileImageSourceTest::_tilesWithinOneCoarserTileShareItsFetch()
{
    const QByteArray placeholder = bingNoTileBody();
    QVERIFY(!placeholder.isEmpty());

    // The four tiles of one coarser tile, none with imagery of its own, and the color of the quarter each one is
    const QList<TileMath::TileKey> keys = {{4420, 2860, 13}, {4421, 2860, 13}, {4420, 2861, 13}, {4421, 2861, 13}};
    const QList<QColor> colors = {Qt::red, Qt::green, Qt::blue, Qt::yellow};
    CannedNetworkAccessManager nam;
    nam.body = placeholder;
    nam.answers = QList<CannedAnswer>(4, CannedAnswer{.body = placeholder});
    nam.answers.append(CannedAnswer{.body = quarteredPngBody()});
    nam.holdReplies = true;
    TileImageSource source(QStringLiteral("Bing Hybrid"), nullptr, &nam);
    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);
    QSignalSpy failedSpy(&source, &TileImageSource::tileImageFailed);

    UnitTestTileGenerator::setForcedMissCount(100);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    QList<int> requestIds;
    for (const TileMath::TileKey& key : keys) {
        requestIds.append(source.requestTileImage(key));
    }
    QTRY_COMPARE_WITH_TIMEOUT(nam.replies.count(), 4, TestTimeout::mediumMs());
    for (int i = 0; i < 4; i++) {
        nam.replies.at(i)->finishNormally();
    }
    QTRY_COMPARE_GE_WITH_TIMEOUT(nam.replies.count(), 5, TestTimeout::mediumMs());

    // One of them is no longer wanted: the fetch goes on for the others
    source.cancelRequest(requestIds.last());

    // The one fetch of the coarser tile answers all of them, each with its own quarter
    nam.replies.at(4)->finishNormally();
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 3, TestTimeout::mediumMs());
    for (const QList<QVariant>& ready : readySpy) {
        const qsizetype index = requestIds.indexOf(ready.at(0).toInt());
        QVERIFY(index >= 0 && index < 3);
        QCOMPARE(ready.at(1).value<QImage>().pixelColor(0, 0), colors.at(index));
    }
    QCOMPARE(nam.requestCount, 5);
    QCOMPARE(source.pendingCount(), 0);
    QVERIFY(failedSpy.isEmpty());
}

void TileImageSourceTest::_cachedUnusableTileFallsBackToNetwork()
{
    // Pre-seed the shared cache with an undecodable body: the cache-hit path
    // must treat it as a miss and recover via the network — failing would
    // wedge the tile on the same bytes every paced retry
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");
    const TileMath::TileKey key{kKey.x + 15, kKey.y, kKey.zoom};
    // The cache worker runs tasks in order: the store lands before the lookup
    QGCMapEngine::cacheTile(type, key.x, key.y, key.zoom, QByteArrayLiteral("garbage"), QStringLiteral("png"));

    CannedNetworkAccessManager nam;
    nam.body = pngBody();
    QVERIFY(!nam.body.isEmpty());
    TileImageSource source(type, nullptr, &nam);
    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);
    QSignalSpy failedSpy(&source, &TileImageSource::tileImageFailed);

    const int requestId = source.requestTileImage(key);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(readySpy.first().at(0).toInt(), requestId);
    QCOMPARE(nam.requestCount, 1);  // cache hit rejected, recovered from the network
    QVERIFY(failedSpy.isEmpty());

    // Write-back replaces the bad entry (the tile cache saves an upsert), so a
    // repeat request is served from the cache without another network fetch
    source.requestTileImage(key);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 2, TestTimeout::mediumMs());
    QCOMPARE(nam.requestCount, 1);
    QVERIFY(failedSpy.isEmpty());
}

void TileImageSourceTest::_cachedPlaceholderShowsCoarserTile()
{
    // The download of an offline tile set keeps the placeholder as a tile
    const QString type = QStringLiteral("Bing Hybrid");
    const TileMath::TileKey key{4401, 2866, 13};
    QGCMapEngine::cacheTile(type, key.x, key.y, key.zoom, bingNoTileBody(), QStringLiteral("png"));
    QGCMapEngine::cacheTile(type, key.x >> 1, key.y >> 1, key.zoom - 1, quarteredPngBody(), QStringLiteral("png"));

    CannedNetworkAccessManager nam;
    TileImageSource source(type, nullptr, &nam);
    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);
    source.requestTileImage(key);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(readySpy.first().at(1).value<QImage>().pixelColor(0, 0), QColor(Qt::green));
    QCOMPARE(nam.requestCount, 0);
}

void TileImageSourceTest::_tileWithoutUrlFailsWithoutARequest()
{
    // VWorld has tiles of Korea only
    CannedNetworkAccessManager nam;
    TileImageSource source(QStringLiteral("VWorld Street Map"), nullptr, &nam);
    QSignalSpy failedSpy(&source, &TileImageSource::tileImageFailed);
    UnitTestTileGenerator::setForcedMissCount(1);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });

    expectLogMessage("GeoMap.TileImageSource", QtWarningMsg, QRegularExpression(QStringLiteral("outside the area")));
    source.requestTileImage(TileMath::TileKey{4421, 2866, 13});
    QTRY_COMPARE_WITH_TIMEOUT(failedSpy.count(), 1, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(failedSpy.first().at(1).toBool(), true);
    QCOMPARE(nam.requestCount, 0);
}

void TileImageSourceTest::_cancelledDownloadIsKept()
{
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");
    const TileMath::TileKey joinedKey{kKey.x + 16, kKey.y, kKey.zoom};
    const TileMath::TileKey cachedKey{kKey.x + 16, kKey.y + 1, kKey.zoom};

    CannedNetworkAccessManager nam;
    nam.body = quarteredPngBody();  // not what the tile generator serves
    nam.holdReplies = true;
    TileImageSource source(type, nullptr, &nam);
    QSignalSpy readySpy(&source, &TileImageSource::tileImageReady);
    QSignalSpy failedSpy(&source, &TileImageSource::tileImageFailed);

    UnitTestTileGenerator::setForcedMissCount(2);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    const int joinedId = source.requestTileImage(joinedKey);
    const int cachedId = source.requestTileImage(cachedKey);
    QTRY_COMPARE_WITH_TIMEOUT(nam.requestCount, 2, TestTimeout::mediumMs());
    source.cancelRequest(joinedId);
    source.cancelRequest(cachedId);
    source.cancelRequest(cachedId);  // double cancel is a no-op
    QCOMPARE(source.pendingCount(), 0);

    // Wanted again while its download is under way
    const int joinedAgain = source.requestTileImage(joinedKey);
    nam.replies.at(0)->finishNormally();
    nam.replies.at(1)->finishNormally();
    QCOMPARE(readySpy.count(), 1);
    QCOMPARE(readySpy.first().at(0).toInt(), joinedAgain);

    // And after it
    const int cachedAgain = source.requestTileImage(cachedKey);
    QTRY_COMPARE_WITH_TIMEOUT(readySpy.count(), 2, TestTimeout::mediumMs());
    QCOMPARE(readySpy.last().at(0).toInt(), cachedAgain);
    QCOMPARE(readySpy.last().at(1).value<QImage>().size(), QSize(64, 64));
    QCOMPARE(nam.requestCount, 2);
    QVERIFY(failedSpy.isEmpty());
}

void TileImageSourceTest::_downloadsWaitTheirTurn()
{
    const QString type = mapType();
    QVERIFY2(!type.isEmpty(), "no non-elevation map provider registered");
    constexpr int kLimit = TileImageSource::kMaxConcurrentDownloads;

    CannedNetworkAccessManager nam;
    nam.body = pngBody();
    nam.holdReplies = true;
    TileImageSource source(type, nullptr, &nam);

    UnitTestTileGenerator::setForcedMissCount(kLimit + 2);
    const auto guard = qScopeGuard([] { UnitTestTileGenerator::setForcedMissCount(0); });
    QList<int> requestIds;
    for (int i = 0; i < (kLimit + 2); i++) {
        requestIds.append(source.requestTileImage(TileMath::TileKey{kKey.x + i, kKey.y + 2, kKey.zoom}));
    }
    QVERIFY(UnitTestTileGenerator::waitForTileCache());
    QCOMPARE(nam.requestCount, kLimit);

    // The first in the queue leaves the view, and the one behind it takes the turn
    source.cancelRequest(requestIds.at(kLimit));
    nam.replies.first()->finishNormally();
    QCOMPARE(nam.requestCount, kLimit + 1);
    QCOMPARE(nam.lastUrl, UrlFactory::getTileURL(type, kKey.x + kLimit + 1, kKey.y + 2, kKey.zoom));
}

UT_REGISTER_TEST(TileImageSourceTest)
