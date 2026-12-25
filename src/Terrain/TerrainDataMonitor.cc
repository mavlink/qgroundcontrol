#include "TerrainDataMonitor.h"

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

    return TerrainDataInfo{
        .version = version,
        .noticeText = document.value(QStringLiteral("notice")).toObject().value(QStringLiteral("text")).toString(),
    };
}

/// The QNetworkAccessManager is created on first use, not here: this application static may be
/// touched before the QCoreApplication exists, and constructing a QNetworkAccessManager without an
/// application asserts, since its file backend factory is an application static of its own.
TerrainDataMonitor::TerrainDataMonitor(QObject* parent)
    : QObject(parent)
{}

TerrainDataMonitor* TerrainDataMonitor::instance()
{
    return _terrainDataMonitor();
}

void TerrainDataMonitor::check()
{
    if (_versionChecked || _checking) {
        return;
    }

    _checking = true;
    _fetchTileJson([this](std::optional<QByteArray> tileJson) {
        const std::optional<TerrainDataInfo> info = tileJson ? TerrainDataInfo::fromTileJson(*tileJson) : std::nullopt;
        if (!info) {
            _finishCheck(false);
            return;
        }

        _updateCachedVersion(info->version, [this, info = *info](std::optional<TerrainCacheUpdate> update) {
            if (!update) {
                // The cache kept its tiles and their version
                qCWarning(TerrainDataMonitorLog) << "tile cache did not record terrain data version" << info.version;
                _finishCheck(false);
                return;
            }
            if (update->tilesDeleted) {
                qCDebug(TerrainDataMonitorLog) << "cached terrain tiles discarded for data version" << info.version;
                emit dataVersionChanged(info.version);
            }
            // A set that had yet to download its first tile is deleted with the others
            if (update->tilesDeleted || !update->deletedTileSets.isEmpty()) {
                _tellUser(info, *update);
            }
            _finishCheck(true);
        });
    });
}

void TerrainDataMonitor::whenVersionChecked(const QObject* context, std::function<void(bool versionChecked)> done)
{
    if (_versionChecked) {
        done(true);
        return;
    }

    (void) connect(this, &TerrainDataMonitor::checkFinished, context, done, Qt::SingleShotConnection);
    check();
}

void TerrainDataMonitor::_finishCheck(bool versionChecked)
{
    _checking = false;
    _versionChecked = versionChecked;
    emit checkFinished(versionChecked);
}

void TerrainDataMonitor::_fetchTileJson(std::function<void(std::optional<QByteArray> tileJson)> done)
{
    if (!_networkManager) {
        _networkManager = new QNetworkAccessManager(this);
        QGCNetworkHelper::configureProxy(_networkManager);
    }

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

void TerrainDataMonitor::_tellUser(const TerrainDataInfo& info, const TerrainCacheUpdate& update)
{
    // The publisher's notice says what was wrong with the data. What that did to this
    // installation, and what is left for the user to do, it cannot know.
    QStringList paragraphs;
    paragraphs.append(tr("An error in QGroundControl's terrain elevation data was corrected in version %1.").arg(info.version));
    if (!info.noticeText.isEmpty()) {
        paragraphs.append(tr("What changed: %1").arg(info.noticeText));
    }
    if (update.tilesDeleted) {
        paragraphs.append(
            tr("Terrain you had already downloaded may hold the error and was removed. It downloads "
               "again as you use it, which needs an internet connection."));
    }
    if (!update.deletedTileSets.isEmpty()) {
        paragraphs.append(tr("These offline terrain tile sets were removed: %1. Create them again to have "
                             "their terrain offline.")
                              .arg(update.deletedTileSets.join(QStringLiteral(", "))));
    }
    paragraphs.append(
        tr("Plans made with the old data are not updated: check any that use terrain heights in "
           "the affected area. Terrain already stored on a vehicle is not updated either."));

    qgcApp()->showAppMessage(paragraphs.join(QStringLiteral("\n\n")), tr("Terrain Data Corrected"));
}

void TerrainDataMonitor::_updateCachedVersion(const QString& version, std::function<void(std::optional<TerrainCacheUpdate> update)> done)
{
    getQGCMapEngine()->ensureInitialized();

    QGCUpdateDataVersionTask* const task = new QGCUpdateDataVersionTask(QString::fromLatin1(QGCTerrainElevationProvider::kProviderKey), version);
    // The cache worker thread emits the task's signals. With this object as their context, the
    // handlers are queued to its thread, the main one, where the tile sets and dialogs live.
    (void) connect(task, &QGCUpdateDataVersionTask::versionUpdated, this, [done](bool tilesDeleted, const QList<quint64>& deletedSetIDs, const QStringList& deletedSetNames) {
        if (!deletedSetIDs.isEmpty()) {
            QGCMapEngineManager::instance()->removeDeletedTileSets(deletedSetIDs);
        }
        done(TerrainCacheUpdate{.tilesDeleted = tilesDeleted, .deletedTileSets = deletedSetNames});
    });
    (void) connect(task, &QGCMapTask::error, this, [done]() { done(std::nullopt); });
    if (!getQGCMapEngine()->addTask(task)) {
        task->deleteLater();
        done(std::nullopt);
    }
}
