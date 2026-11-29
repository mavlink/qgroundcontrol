#include "TerrainDataMonitor.h"

#include <algorithm>

#include <QtCore/QApplicationStatic>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonParseError>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>

#include "ElevationMapProvider.h"
#include "QGCApplication.h"
#include "QGCLoggingCategory.h"
#include "QGCMapEngine.h"
#include "QGCMapEngineManager.h"
#include "QGCMapTasks.h"
#include "QGCNetworkHelper.h"

QGC_LOGGING_CATEGORY(TerrainDataMonitorLog, "Terrain.TerrainDataMonitor")

Q_APPLICATION_STATIC(TerrainDataMonitor, _terrainDataMonitor);

std::optional<TerrainDataInfo> TerrainDataInfo::fromTileJson(const QByteArray& tileJson)
{
    QJsonParseError parseError;
    const QJsonObject document = QJsonDocument::fromJson(tileJson, &parseError).object();
    if (parseError.error != QJsonParseError::NoError) {
        // Something answered in the server's place, such as a captive portal's sign-in page
        qCWarning(TerrainDataMonitorLog) << "tilejson.json is not JSON:" << parseError.errorString();
        return std::nullopt;
    }
    const QString version = document.value(QStringLiteral("version")).toString();
    if (version.isEmpty()) {
        qCWarning(TerrainDataMonitorLog) << "tilejson.json has no version";
        return std::nullopt;
    }

    const QJsonObject notice = document.value(QStringLiteral("notice")).toObject();
    return TerrainDataInfo{
        .version = version,
        .critical = notice.value(QStringLiteral("severity")).toString() == QStringLiteral("critical"),
        .noticeText = notice.value(QStringLiteral("text")).toString(),
    };
}

TerrainDataMonitor::TerrainDataMonitor(QObject* parent)
    : QObject(parent)
    , _networkManager(new QNetworkAccessManager(this))
{
    QGCNetworkHelper::configureProxy(_networkManager);

    _checkTimer.setSingleShot(true);
    (void) connect(&_checkTimer, &QTimer::timeout, this, &TerrainDataMonitor::_check);

    // Connected first, so that whoever else hears the signal already sees the new generation
    (void) connect(this, &TerrainDataMonitor::dataVersionChanged, this, [this]() { _dataGeneration++; });
}

TerrainDataMonitor* TerrainDataMonitor::instance()
{
    return _terrainDataMonitor();
}

void TerrainDataMonitor::start()
{
    if (_started) {
        return;
    }

    _started = true;
    _check();
}

void TerrainDataMonitor::_check()
{
    if (_checking) {
        return;
    }

    _checking = true;
    _fetchTileJson([this](std::optional<QByteArray> tileJson) {
        _checking = false;
        if (!tileJson) {
            _checkTimer.start(_retryDelay);
            _retryDelay = std::min(_retryDelay * 2, kCheckInterval);
            return;
        }
        _retryDelay = kFirstRetryDelay;
        _checkTimer.start(kCheckInterval);
        processTileJson(*tileJson);
    });
}

void TerrainDataMonitor::_fetchTileJson(std::function<void(std::optional<QByteArray> tileJson)> done)
{
    const QUrl url(QString::fromLatin1(QGCTerrainElevationProvider::kTileJsonURL));
    QNetworkReply* const reply = _networkManager->get(QGCNetworkHelper::createRequest(url));
    (void) connect(reply, &QNetworkReply::finished, this, [reply, done]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            // Expected while offline: the cache and its version stay as they are
            qCDebug(TerrainDataMonitorLog) << "tilejson.json not fetched:" << reply->errorString();
            done(std::nullopt);
            return;
        }
        done(reply->readAll());
    });
}

void TerrainDataMonitor::processTileJson(const QByteArray& tileJson)
{
    const std::optional<TerrainDataInfo> info = TerrainDataInfo::fromTileJson(tileJson);
    if (!info || _updating) {
        return;
    }

    _updating = true;
    _updateCachedVersion(info->version, [this, info = *info](std::optional<bool> tilesDeleted) {
        _cachedVersionUpdated(info, tilesDeleted);
    });
}

void TerrainDataMonitor::_cachedVersionUpdated(const TerrainDataInfo& info, std::optional<bool> tilesDeleted)
{
    _updating = false;
    if (!tilesDeleted) {
        // The cache kept its tiles and their version, so the next check tries again
        qCWarning(TerrainDataMonitorLog) << "tile cache did not record terrain data version" << info.version;
        return;
    }

    // With persistence disabled the cache never holds the tiles this session decoded, so it
    // reports nothing deleted when their version is replaced
    const bool replacedThisSession = !_sessionVersion.isEmpty() && (_sessionVersion != info.version);
    _sessionVersion = info.version;
    if (*tilesDeleted || replacedThisSession) {
        emit dataVersionChanged(info.version);
    }
    if (!*tilesDeleted) {
        // Nothing this installation had downloaded is affected, so there is nothing to tell
        return;
    }

    qCDebug(TerrainDataMonitorLog) << "cached terrain tiles discarded for data version" << info.version;

    // The publisher's notice says what changed in the data. What that did to this installation,
    // and what is left for the user to do, it cannot know.
    QStringList paragraphs;
    paragraphs.append(
        info.critical
            ? tr("An error in QGroundControl's terrain elevation data was corrected in version %1.").arg(info.version)
            : tr("QGroundControl's terrain elevation data was updated to version %1.").arg(info.version));
    if (!info.noticeText.isEmpty()) {
        paragraphs.append(tr("What changed: %1").arg(info.noticeText));
    }
    QString consequences =
        tr("Terrain you had already downloaded was removed. Offline map sets that were complete "
           "download their terrain again now. Other terrain downloads again as you use it. Both need "
           "an internet connection.");
    if (info.critical) {
        consequences += QLatin1Char(' ');
        consequences +=
            tr("Plans made with the old data are not updated: check any that use terrain heights in the "
               "affected area. Terrain already stored on a vehicle is not updated either.");
    }
    paragraphs.append(consequences);

    qgcApp()->showAppMessage(paragraphs.join(QStringLiteral("\n\n")),
                             info.critical ? tr("Terrain Data Corrected") : tr("Terrain Data Updated"));
}

void TerrainDataMonitor::_updateCachedVersion(const QString& version,
                                              std::function<void(std::optional<bool> tilesDeleted)> done)
{
    getQGCMapEngine()->ensureInitialized();

    QGCUpdateDataVersionTask* const task =
        new QGCUpdateDataVersionTask(QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey), version);
    // The cache worker thread emits the task's signals. With this object as their context, the
    // handlers are queued to its thread, the main one, where the tile sets and dialogs live.
    (void) connect(task, &QGCUpdateDataVersionTask::versionUpdated, this,
                   [done](bool tilesDeleted, const QList<quint64>& requeuedSets) {
                       done(tilesDeleted);
                       if (!requeuedSets.isEmpty()) {
                           // Unlike the rest of the cache, an offline tile set is not downloaded
                           // again by being used
                           QGCMapEngineManager::instance()->resumeTileSets(requeuedSets);
                       }
                   });
    (void) connect(task, &QGCMapTask::error, this, [done]() { done(std::nullopt); });
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
        done(std::nullopt);
    }
}
