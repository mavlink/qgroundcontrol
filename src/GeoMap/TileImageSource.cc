/****************************************************************************
 *
 * (c) 2009-2024 QGROUNDCONTROL PROJECT <http://www.qgroundcontrol.org>
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "TileImageSource.h"

#include <memory>

#include <QtCore/QFile>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>

#include "MapProvider.h"
#include "QGCCacheTile.h"
#include "QGCLoggingCategory.h"
#include "QGCMapEngine.h"
#include "QGCMapTasks.h"
#include "QGCMapUrlEngine.h"
#include "TileServerPauses.h"

QGC_LOGGING_CATEGORY(GeoMapTileImageSourceLog, "GeoMap.TileImageSource")
QGC_LOGGING_CATEGORY(GeoMapTileImageSourceVerboseLog, "GeoMap.TileImageSource.Verbose")

namespace {

// Bing serves a placeholder image instead of an HTTP error where it has no
// imagery; delivering or caching it as a tile would drape it onto patches
bool isBingEmptyTile(int mapId, const QByteArray& data)
{
    static const QByteArray bingNoTileImage = [] {
        QFile file(QStringLiteral(":/res/BingNoTileBytes.dat"));
        return file.open(QFile::ReadOnly) ? file.readAll() : QByteArray();
    }();

    if (bingNoTileImage.isEmpty() || (data != bingNoTileImage)) {
        return false;
    }
    const SharedMapProvider provider = UrlFactory::getMapProviderFromMapId(mapId);
    return provider && provider->isBingProvider();
}

bool isRefusal(int mapId, const QByteArray& data)
{
    const SharedMapProvider provider = UrlFactory::getMapProviderFromMapId(mapId);
    return provider && provider->isRefusalImage(data);
}

}  // namespace

TileImageSource::TileImageSource(const QString& mapType, QObject* parent, QNetworkAccessManager* networkManager)
    : QObject(parent)
    , _mapType(mapType)
    , _mapId(UrlFactory::getMapIdFromProviderType(mapType))
    , _networkManager(networkManager ? networkManager : new QNetworkAccessManager(this))
{
    getQGCMapEngine()->ensureInitialized();

    const SharedMapProvider provider = UrlFactory::getMapProviderFromMapId(_mapId);
    _hasServer = !provider || provider->hasServer();
    if (_mapId < 0) {
        qCWarning(GeoMapTileImageSourceLog) << "unknown map type" << _mapType << "- all tile requests will fail";
    }
}

QImage TileImageSource::imageWithin(const QImage& image, const TileMath::TileKey& imageKey, const TileMath::TileKey& key)
{
    const int levels = key.zoom - imageKey.zoom;
    if (levels <= 0) {
        return image;
    }
    const double width = static_cast<double>(image.width()) / (1 << levels);
    const double height = static_cast<double>(image.height()) / (1 << levels);
    const int column = key.x - (imageKey.x << levels);
    const int row = key.y - (imageKey.y << levels);
    // An image of fewer pixels than tiles at this depth has parts under a pixel: the last ones are the last pixel
    return image.copy(QRect(qMin(qRound(column * width), image.width() - 1), qMin(qRound(row * height), image.height() - 1), qMax(1, qRound(width)), qMax(1, qRound(height))));
}

int TileImageSource::requestTileImage(const TileMath::TileKey& key)
{
    const int requestId = ++_requestIdCounter;
    _pending.insert(requestId);

    if (_mapId < 0) {
        _failAsync(requestId, true);  // unknown provider: don't spam the cache/URL factory per request
        return requestId;
    }
    qCDebug(GeoMapTileImageSourceVerboseLog) << "requestTileImage: key" << key << "requestId" << requestId;

    // Start from the finest tile the provider actually has: past its maximumZoom() the server
    // answers with a placeholder that decodes fine, so the coarser-tile fallback would never
    // kick in. Asking for the ancestor straight away gives the requested tile its part of it.
    const SharedMapProvider provider = UrlFactory::getMapProviderFromMapId(_mapId);
    const int maximumZoom = provider ? provider->maximumZoom() : TileMath::kMaxZoom;
    _lookUp(requestId, key, TileMath::ancestorAtZoom(key, maximumZoom));
    return requestId;
}

void TileImageSource::_lookUp(int requestId, const TileMath::TileKey& requestedKey, const TileMath::TileKey& key)
{
    if (_tilesWithoutImagery.contains(key)) {
        if (!_lookUpCoarserTile(requestId, requestedKey, key)) {
            // Asking for it again would get the same answer, on every retry of a tile that stays in view
            qCDebug(GeoMapTileImageSourceLog) << "tile" << requestedKey << "is known to have no imagery";
            _failAsync(requestId, true);
        }
        return;
    }

    _requestLookup.insert(requestId, key);
    const auto lookup = _lookups.find(key);
    if (lookup != _lookups.end()) {
        lookup->waiters.append(Waiter{requestId, requestedKey});
        return;
    }
    _lookups.insert(key, Lookup{{Waiter{requestId, requestedKey}}, nullptr});

    QGCFetchTileTask* const task = QGCMapEngine::createFetchTileTask(_mapType, key.x, key.y, key.zoom);
    connect(task, &QGCFetchTileTask::tileFetched, this, [this, key](QGCCacheTile* tile) {
        const std::unique_ptr<QGCCacheTile> guard(tile);  // caller-owned per task contract
        if (!_stillWanted(key)) {
            return;                                       // cancelled while the lookup was in flight
        }
        if (!tile || tile->img.isEmpty()) {
            qCDebug(GeoMapTileImageSourceLog) << "tile" << key << "cache returned empty tile, fetching from network";
            _fetchFromNetwork(key);
            return;
        }
        _deliver(key, tile->img);
    });
    connect(task, &QGCMapTask::error, this, [this, key](QGCMapTask::TaskType, const QString&) {
        if (!_stillWanted(key)) {
            return;
        }
        qCDebug(GeoMapTileImageSourceVerboseLog) << "tile" << key << "not cached, fetching from network";
        _fetchFromNetwork(key);
    });

    if (!getQGCMapEngine()->addTask(task)) {
        qCDebug(GeoMapTileImageSourceLog) << "could not queue cache lookup for" << key;
        task->deleteLater();  // never enqueued: the worker will not clean it up
        for (const Waiter& waiter : _takeWaiters(key)) {
            _failAsync(waiter.requestId, false);
        }
    }
}

bool TileImageSource::_lookUpCoarserTile(int requestId, const TileMath::TileKey& requestedKey, const TileMath::TileKey& key)
{
    if ((key.zoom <= TileMath::kMinZoom) || ((requestedKey.zoom - key.zoom) >= kMaxCoarserTileLevels)) {
        return false;
    }
    _lookUp(requestId, requestedKey, TileMath::TileKey{key.x >> 1, key.y >> 1, key.zoom - 1});
    return true;
}

bool TileImageSource::_stillWanted(const TileMath::TileKey& key)
{
    const auto lookup = _lookups.constFind(key);
    if (lookup == _lookups.cend()) {
        return false;
    }
    if (lookup->waiters.isEmpty()) {
        _lookups.erase(lookup);
        return false;
    }
    return true;
}

QList<TileImageSource::Waiter> TileImageSource::_takeWaiters(const TileMath::TileKey& key)
{
    return _lookups.take(key).waiters;
}

void TileImageSource::_failAsync(int requestId, bool forGood)
{
    // Deliver asynchronously so callers see one consistent flow
    QMetaObject::invokeMethod(
        this,
        [this, requestId, forGood] {
            if (_pending.contains(requestId)) {
                _finishFailed(requestId, forGood);
            }
        },
        Qt::QueuedConnection);
}

void TileImageSource::cancelRequest(int requestId)
{
    if (!_pending.remove(requestId)) {
        return;
    }
    const auto requestLookup = _requestLookup.constFind(requestId);
    if (requestLookup == _requestLookup.cend()) {
        return;
    }
    const TileMath::TileKey key = *requestLookup;
    _requestLookup.erase(requestLookup);
    const auto lookup = _lookups.find(key);
    if (lookup == _lookups.end()) {
        return;
    }
    lookup->waiters.removeIf([requestId](const Waiter& waiter) { return waiter.requestId == requestId; });
    // A cache lookup in flight, or a fetch that waits for the server, cannot be stopped: it finds that nothing waits for it when it answers
    if (lookup->waiters.isEmpty() && lookup->reply) {
        QNetworkReply* const reply = lookup->reply;
        _lookups.erase(lookup);
        reply->abort();  // finished handler is a no-op once the lookup is gone
    }
}

void TileImageSource::_fetchFromNetwork(const TileMath::TileKey& key)
{
    if (!_hasServer) {
        _showCoarserTile(key, _takeWaiters(key));
        return;
    }
    const bool held = TileServerPauses::instance()->hold(_mapType, this, [this, key] {
        if (!_stillWanted(key)) {
            return false;
        }
        _startNetworkFetch(key);
        return true;
    });
    if (!held) {
        _startNetworkFetch(key);
    }
}

void TileImageSource::_startNetworkFetch(const TileMath::TileKey& key)
{
    const QNetworkRequest request = UrlFactory::getNetworkRequest(_mapId, key.x, key.y, key.zoom);
    QNetworkReply* const reply = _networkManager->get(request);
    _lookups[key].reply = reply;

    connect(reply, &QNetworkReply::finished, this, [this, key, reply] {
        reply->deleteLater();
        const auto lookup = _lookups.find(key);
        if ((lookup == _lookups.end()) || (lookup->reply != reply)) {
            return;  // cancelled (abort also lands here)
        }
        if (TileServerPauses::instance()->replyFinished(_mapType, reply)) {
            lookup->reply = nullptr;
            _fetchFromNetwork(key);  // once the server takes requests again
            return;
        }
        // Finishing a request can cancel another one: each is checked as its turn comes
        const QList<Waiter> waiters = _takeWaiters(key);
        const auto failAll = [this, &waiters](bool forGood) {
            for (const Waiter& waiter : waiters) {
                if (_pending.contains(waiter.requestId)) {
                    _finishFailed(waiter.requestId, forGood);
                }
            }
        };
        const bool hasNoTile = TileServerPauses::hasNoTile(reply);
        if ((reply->error() != QNetworkReply::NoError) && !hasNoTile) {
            _warnFailure(key, QStringLiteral("network error: %1 (http %2)").arg(reply->errorString()).arg(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()));
            failAll(TileServerPauses::failsForGood(reply));
            return;
        }
        const QByteArray data = reply->readAll();
        if (hasNoTile || isBingEmptyTile(_mapId, data)) {
            _showCoarserTile(key, waiters);
            return;
        }
        if (isRefusal(_mapId, data)) {
            _warnFailure(key, QStringLiteral("the server refused the request with a picture"));
            failAll(true);
            return;
        }
        if (data.isEmpty()) {
            _warnFailure(key, QStringLiteral("network fetch returned empty body"));
            failAll(false);
            return;
        }
        QImage image;
        if (!image.loadFromData(data)) {
            _warnFailure(key, QStringLiteral("network body failed to decode, %1 bytes").arg(data.size()));
            failAll(false);  // never cache undecodable bodies (e.g. HTTP-200 error pages)
            return;
        }
        // Store back so the shared cache serves this tile from now on
        const QString format = UrlFactory::getImageFormat(_mapType, data);
        if (format.isEmpty()) {
            // Decodable, but of no format the cache would be read back with
            qCDebug(GeoMapTileImageSourceLog) << "tile" << key << "of an unknown image format, not cached";
        } else {
            qCDebug(GeoMapTileImageSourceVerboseLog) << "tile" << key << "fetched from network, caching";
            QGCMapEngine::cacheTile(_mapType, key.x, key.y, key.zoom, data, format);
        }
        _finishSucceeded(waiters, key, image);
    });
}

void TileImageSource::_showCoarserTile(const TileMath::TileKey& key, const QList<Waiter>& waiters)
{
    if (_tilesWithoutImagery.size() >= _maxTilesWithoutImagery) {
        _tilesWithoutImagery.clear();
    }
    _tilesWithoutImagery.insert(key);
    qCDebug(GeoMapTileImageSourceLog) << "tile" << key << "has no imagery, trying the tile it is within";
    for (const Waiter& waiter : waiters) {
        if (!_pending.contains(waiter.requestId) || _lookUpCoarserTile(waiter.requestId, waiter.requestedKey, key)) {
            continue;
        }
        if (_hasServer) {
            _warnFailure(waiter.requestedKey, QStringLiteral("no imagery in it or the %1 levels above it").arg(kMaxCoarserTileLevels));
        }
        _finishFailed(waiter.requestId, true);
    }
}

void TileImageSource::_deliver(const TileMath::TileKey& key, const QByteArray& data)
{
    QImage image;
    if (isBingEmptyTile(_mapId, data) || isRefusal(_mapId, data) || !image.loadFromData(data)) {
        // An unusable cached body (placeholder, refusal or corrupt) is a miss, not a
        // failure: failing here would re-read the same bytes on every paced
        // retry, blocking the network fallback until cache eviction
        qCDebug(GeoMapTileImageSourceLog) << "tile" << key << "cached entry unusable, fetching from network";
        _fetchFromNetwork(key);
        return;
    }
    qCDebug(GeoMapTileImageSourceVerboseLog) << "tile" << key << "served from cache";
    _finishSucceeded(_takeWaiters(key), key, image);
}

void TileImageSource::_finishSucceeded(const QList<Waiter>& waiters, const TileMath::TileKey& key, const QImage& image)
{
    for (const Waiter& waiter : waiters) {
        if (!_pending.remove(waiter.requestId)) {
            continue;
        }
        _requestLookup.remove(waiter.requestId);
        emit tileImageReady(waiter.requestId, imageWithin(image, key, waiter.requestedKey));
    }
}

void TileImageSource::_finishFailed(int requestId, bool forGood)
{
    _pending.remove(requestId);
    _requestLookup.remove(requestId);
    emit tileImageFailed(requestId, forGood);
}

void TileImageSource::_warnFailure(const TileMath::TileKey& key, const QString& reason)
{
    // Fetch failures must be visible without logging configuration (matches
    // the map tile / terrain query convention), but repeats are throttled so
    // an outage doesn't flood the log
    if (!_failureWarnTimer.isValid() || (_failureWarnTimer.elapsed() >= kFailureWarnIntervalMs)) {
        _failureWarnTimer.restart();
        qCWarning(GeoMapTileImageSourceLog) << "tile" << key << "failed:" << reason;
    } else {
        qCDebug(GeoMapTileImageSourceLog) << "tile" << key << "failed:" << reason << "(warning suppressed)";
    }
}
