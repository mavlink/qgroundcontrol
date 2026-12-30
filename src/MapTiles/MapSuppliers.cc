#include "MapSuppliers.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QtMath>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtPositioning/QGeoCoordinate>

#include "QGCLoggingCategory.h"
#include "QGCNetworkHelper.h"
#include "RuntimeScheduler.h"

QGC_LOGGING_CATEGORY(MapSuppliersLog, "MapTiles.MapSuppliers")

MapSuppliers::MapSuppliers(RuntimeScheduler* scheduler, QObject* parent)
    : QObject(parent)
    , _scheduler(RuntimeScheduler::orDefault(scheduler, this))
{}

MapSuppliers::~MapSuppliers() = default;

QStringList MapSuppliers::suppliersAt(const QUrl& listUrl, const QGeoCoordinate& center, double zoomLevel, const QSizeF& viewportSize)
{
    const auto found = _lists.constFind(listUrl);
    if ((found == _lists.cend()) || found->areas.isEmpty()) {
        _fetch(listUrl);
        return {};
    }
    if (!center.isValid()) {
        return {};
    }

    // Half the diagonal, as the map can be turned
    constexpr double kTilePixels = 256.;
    const double radiusPixels = std::hypot(viewportSize.width(), viewportSize.height()) / 2.;
    const double longitudeRadius = radiusPixels * 360. / (kTilePixels * std::exp2(zoomLevel));
    const double latitudeRadius = longitudeRadius * std::cos(qDegreesToRadians(center.latitude()));
    const int zoom = qRound(zoomLevel);

    // Where nobody has data of this zoom level the map shows coarser tiles, whose suppliers are then the ones to name
    int shownZoom = -1;
    QHash<qsizetype, double> scores;
    for (const Area& area : found->areas) {
        const int areaZoom = std::min(zoom, area.maxZoom);
        if ((area.minZoom > zoom) || (areaZoom < shownZoom) || (area.south > (center.latitude() + latitudeRadius)) || (area.north < (center.latitude() - latitudeRadius))) {
            continue;
        }
        // The short way around the globe
        const double longitudeDistance = std::abs(std::remainder(((area.west + area.east) / 2.) - center.longitude(), 360.));
        if (longitudeDistance > (((area.east - area.west) / 2.) + longitudeRadius)) {
            continue;
        }
        if (areaZoom > shownZoom) {
            shownZoom = areaZoom;
            scores.clear();
        }
        const auto score = scores.find(area.supplier);
        if (score == scores.end()) {
            (void) scores.insert(area.supplier, area.score);
        } else {
            *score = std::max(*score, area.score);
        }
    }

    QList<qsizetype> suppliers = scores.keys();
    std::ranges::sort(suppliers, [&scores](qsizetype a, qsizetype b) {
        const double scoreA = scores.value(a);
        const double scoreB = scores.value(b);
        return (scoreA != scoreB) ? (scoreA > scoreB) : (a < b);
    });
    QStringList names;
    for (const qsizetype supplier : std::as_const(suppliers)) {
        names.append(found->names.at(supplier));
    }
    return names;
}

void MapSuppliers::_fetch(const QUrl& listUrl)
{
    SupplierList& list = _lists[listUrl];
    if (list.fetching || (_scheduler->nowUs() < list.retryAtUs)) {
        return;
    }
    if (!_networkManager) {
        if (!_listDownloadsEnabled) {
            return;
        }
        _networkManager = new QNetworkAccessManager(this);
        QGCNetworkHelper::configureProxy(_networkManager);
    }

    list.fetching = true;
    QNetworkReply* const reply = _networkManager->get(QGCNetworkHelper::createRequest(listUrl));
    (void) connect(reply, &QNetworkReply::finished, this, [this, reply, listUrl]() {
        reply->deleteLater();
        std::optional<SupplierList> fetched;
        if (reply->error() == QNetworkReply::NoError) {
            fetched = _parse(reply->readAll());
        }
        if (!fetched) {
            // Expected while offline: the map shows its general credit
            qCDebug(MapSuppliersLog) << "no list of suppliers from" << listUrl << reply->errorString();
            SupplierList& failed = _lists[listUrl];
            failed.fetching = false;
            failed.retryAtUs = _scheduler->nowUs() + static_cast<quint64>(std::chrono::microseconds(kRetryInterval).count());
            return;
        }
        (void) _lists.insert(listUrl, *std::move(fetched));
        emit listFetched();
    });
}

std::optional<MapSuppliers::SupplierList> MapSuppliers::_parse(const QByteArray& json)
{
    SupplierList list;
    const QJsonArray contributors = QJsonDocument::fromJson(json).object().value(QStringLiteral("contributors")).toArray();
    for (const QJsonValueConstRef value : contributors) {
        const QJsonObject contributor = value.toObject();
        const QString name = contributor.value(QStringLiteral("attribution")).toString().simplified();
        if (name.isEmpty()) {
            continue;
        }
        // Some are listed twice
        qsizetype supplier = list.names.indexOf(name);
        if (supplier < 0) {
            supplier = list.names.size();
            list.names.append(name);
        }
        const QJsonArray areas = contributor.value(QStringLiteral("coverageAreas")).toArray();
        for (const QJsonValueConstRef areaValue : areas) {
            const QJsonObject area = areaValue.toObject();
            const QJsonArray box = area.value(QStringLiteral("bbox")).toArray();
            if (box.size() != 4) {
                continue;
            }
            list.areas.append(Area{
                .supplier = supplier,
                .south = box.at(0).toDouble(),
                .west = box.at(1).toDouble(),
                .north = box.at(2).toDouble(),
                .east = box.at(3).toDouble(),
                .minZoom = area.value(QStringLiteral("zoomMin")).toInt(),
                .maxZoom = area.value(QStringLiteral("zoomMax")).toInt(),
                .score = area.value(QStringLiteral("score")).toDouble(),
            });
        }
    }
    if (list.areas.isEmpty()) {
        return std::nullopt;
    }
    return list;
}
