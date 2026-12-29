#include "OsmBuildings.h"

#include <utility>
#include <vector>

#include <QtCore/QFileInfo>
#include <QtCore/QPointF>
#include <QtCore/QThread>
#include <QtGui/QPolygonF>

#include "AppMessages.h"
#include "AppSettings.h"
#include "BuildingTile.h"
#include "Fact.h"
#include "FlyViewSettings.h"
#include "OsmParserThread.h"
#include "QGCFileHelper.h"
#include "QGCLoggingCategory.h"
#include "SettingsManager.h"

QGC_LOGGING_CATEGORY(OsmBuildingsLog, "GeoMap.OsmBuildings")

namespace {

using CoordinateRing = QList<QGeoCoordinate>;

/// The parser puts the rings of a multipolygon one after another. Each one ends where it began.
QList<CoordinateRing> splitRings(const std::vector<QGeoCoordinate>& points)
{
    QList<CoordinateRing> rings;
    CoordinateRing ring;
    for (const QGeoCoordinate& point : points) {
        if (!ring.isEmpty() && (point == ring.first())) {
            rings.append(std::exchange(ring, {}));
        } else {
            ring.append(point);
        }
    }
    if (!ring.isEmpty()) {
        rings.append(ring);
    }
    rings.removeIf([](const CoordinateRing& candidate) { return candidate.size() < 3; });
    return rings;
}

bool ringContains(const CoordinateRing& ring, const QGeoCoordinate& coordinate)
{
    QPolygonF polygon;
    for (const QGeoCoordinate& point : ring) {
        polygon.append(QPointF(point.longitude(), point.latitude()));
    }
    return polygon.containsPoint(QPointF(coordinate.longitude(), coordinate.latitude()), Qt::OddEvenFill);
}

/// An update of the app can move its folder on iOS, and with it the files imported to the missions folder
QString currentPath(const QString& filePath)
{
    if (QFileInfo::exists(filePath)) {
        return filePath;
    }
    const QString missionPath = SettingsManager::instance()->appSettings()->missionSavePath();
    const QString movedPath = QGCFileHelper::joinPath(missionPath, QFileInfo(filePath).fileName());
    return (!missionPath.isEmpty() && QFileInfo::exists(movedPath)) ? movedPath : filePath;
}

}  // namespace

OsmBuildings::OsmBuildings(QObject* parent)
    : QObject(parent)
{
    FlyViewSettings* const settings = SettingsManager::instance()->flyViewSettings();
    connect(settings->osmFilePath(), &Fact::rawValueChanged, this, &OsmBuildings::_load);
    connect(settings->buildingLevelHeight(), &Fact::rawValueChanged, this, &OsmBuildings::_updateTiles);
    _load();
}

OsmBuildings::~OsmBuildings()
{
    if (_parser) {
        // The parser lives in its own thread: join that before deleting it from this one
        _parser->thread()->quit();
        _parser->thread()->wait();
        delete _parser;
    }
}

void OsmBuildings::_load()
{
    _loaded = false;
    _setTiles({});
    if (_parsing) {
        return;  // _fileParsed looks at the setting again
    }

    _filePath = SettingsManager::instance()->flyViewSettings()->osmFilePath()->rawValue().toString();
    if (_filePath.isEmpty()) {
        return;
    }
    if (!_parser) {
        _parser = new OsmParserThread();
        connect(_parser, &OsmParserThread::fileParsed, this, &OsmBuildings::_fileParsed);
    }
    _parsing = true;
    _parser->start(currentPath(_filePath));
}

void OsmBuildings::_fileParsed(bool isValid)
{
    _parsing = false;
    if (_filePath != SettingsManager::instance()->flyViewSettings()->osmFilePath()->rawValue().toString()) {
        _load();
        return;
    }
    if (!isValid) {
        QGC::showAppMessage(tr("Could not load the 3D buildings from %1. %2").arg(QFileInfo(_filePath).fileName(), _parser->errorString()));
        return;
    }
    _loaded = true;
    _updateTiles();
    if (_tiles.isEmpty()) {
        QGC::showAppMessage(tr("There are no buildings with a height or a number of levels in %1.").arg(QFileInfo(_filePath).fileName()));
    }
}

void OsmBuildings::_updateTiles()
{
    if (!_loaded) {
        return;
    }

    const double levelHeight = SettingsManager::instance()->flyViewSettings()->buildingLevelHeight()->rawValue().toDouble();
    QList<BuildingFootprint> footprints;
    for (const OsmParserThread::BuildingType_t& building : _parser->mapBuildings()) {
        // Ways that are not buildings have neither
        const double height = (building.height > 0) ? building.height : (building.levels * levelHeight);
        if (height <= 0) {
            continue;
        }
        const qsizetype first = footprints.size();
        for (const CoordinateRing& outline : splitRings(building.points_gps)) {
            footprints.append({.outline = outline, .holes = {}, .height = height});
        }
        for (const CoordinateRing& hole : splitRings(building.points_gps_inner)) {
            for (qsizetype i = first; i < footprints.size(); i++) {
                if (ringContains(footprints[i].outline, hole.first())) {
                    footprints[i].holes.append(hole);
                    break;
                }
            }
        }
    }

    QVariantList tiles;
    for (const BuildingTile& tile : BuildingTile::fromFootprints(footprints)) {
        tiles.append(QVariant::fromValue(tile));
    }
    qCDebug(OsmBuildingsLog) << footprints.size() << "buildings in" << tiles.size() << "tiles";
    _setTiles(tiles);
}

void OsmBuildings::_setTiles(const QVariantList& tiles)
{
    if (tiles.isEmpty() && _tiles.isEmpty()) {
        return;
    }
    _tiles = tiles;
    emit tilesChanged();
}
