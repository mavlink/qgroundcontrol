#include "OsmParserThread.h"

#include <cmath>
#include <exception>
#include <utility>

#include <osmium/handler.hpp>
#include <osmium/io/reader.hpp>
#include <osmium/io/xml_input.hpp>
#include <osmium/visitor.hpp>

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QThread>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(OsmParserThreadLog, "GeoMap.OsmParserThread")

// ============================================================================
// OsmBuildingHandler — libosmium streaming handler
// ============================================================================

class OsmBuildingHandler : public osmium::handler::Handler
{
public:
    OsmBuildingHandler(const QStringList& singleStorey, const QStringList& doubleStoreyLeisure)
        : _singleStorey(singleStorey)
        , _doubleStoreyLeisure(doubleStoreyLeisure)
    {}

    void node(const osmium::Node& node)
    {
        const int64_t nodeId = node.id();
        if (nodeId <= 0) {
            return;
        }

        QGeoCoordinate coord;
        coord.setLatitude(node.location().lat());
        coord.setLongitude(node.location().lon());
        coord.setAltitude(0);

        nodes.insert(static_cast<uint64_t>(nodeId), coord);
    }

    void way(const osmium::Way& way)
    {
        const int64_t wayId = way.id();
        if (wayId == 0) {
            return;
        }

        OsmParserThread::BuildingType_t building;
        for (const auto& nr : way.nodes()) {
            const int64_t refId = nr.ref();
            if (refId <= 0) {
                continue;
            }

            auto it = nodes.constFind(static_cast<uint64_t>(refId));
            if (it == nodes.constEnd()) {
                continue;
            }

            building.points_gps.push_back(it.value());
        }

        for (const auto& tag : way.tags()) {
            const QString key = QString::fromUtf8(tag.key());
            if (key == QStringLiteral("building:levels")) {
                building.levels = QString::fromUtf8(tag.value()).toFloat();
            } else if (key == QStringLiteral("height")) {
                building.height = QString::fromUtf8(tag.value()).toFloat();
            } else if (key == QStringLiteral("building") && building.levels == 0 && building.height == 0) {
                const QString value = QString::fromUtf8(tag.value());
                if (_singleStorey.contains(value)) {
                    building.levels = 1;
                } else {
                    building.levels = 2;
                }
            } else if (key == QStringLiteral("leisure") && building.levels == 0 && building.height == 0) {
                const QString value = QString::fromUtf8(tag.value());
                if (_doubleStoreyLeisure.contains(value)) {
                    building.levels = 2;
                }
            }
        }

        if (building.points_gps.size() > 2) {
            buildings.insert(static_cast<uint64_t>(wayId), building);
        }
    }

    void relation(const osmium::Relation& relation)
    {
        const int64_t relationId = relation.id();
        if (relationId == 0) {
            return;
        }

        OsmParserThread::BuildingType_t building;
        std::vector<int64_t> idsToRemove;
        bool isBuilding = false;
        bool isMultipolygon = false;

        for (const auto& member : relation.members()) {
            if (member.type() == osmium::item_type::way) {
                const int64_t refId = member.ref();
                const QString role = QString::fromUtf8(member.role());
                auto bldItem = buildings.find(static_cast<uint64_t>(refId));
                if (bldItem != buildings.end()) {
                    building.append(bldItem.value().points_gps, role == QStringLiteral("inner"));
                    building.levels = std::fmax(building.levels, bldItem.value().levels);
                    building.height = std::fmax(building.height, bldItem.value().height);
                    idsToRemove.push_back(refId);
                }
            }
        }

        for (const auto& tag : relation.tags()) {
            const QString key = QString::fromUtf8(tag.key());
            if (key == QStringLiteral("type")) {
                if (QString::fromUtf8(tag.value()) == QStringLiteral("multipolygon")) {
                    isMultipolygon = true;
                }
            } else if (key == QStringLiteral("building")) {
                isBuilding = true;
            }
        }

        if (isBuilding) {
            if (building.height == 0) {
                building.levels = (building.levels == 0) ? 2 : building.levels;
            }
        }

        if (isMultipolygon && !idsToRemove.empty()) {
            for (int64_t id : idsToRemove) {
                buildings.remove(static_cast<uint64_t>(id));
            }
            buildings.insert(static_cast<uint64_t>(idsToRemove[0]), building);
        }
    }

    QMap<uint64_t, QGeoCoordinate> nodes;
    QMap<uint64_t, OsmParserThread::BuildingType_t> buildings;

private:
    const QStringList& _singleStorey;
    const QStringList& _doubleStoreyLeisure;
};

// ============================================================================
// BuildingType_t helpers
// ============================================================================

void OsmParserThread::BuildingType_t::append(const std::vector<QGeoCoordinate>& newPoints, bool isInner)
{
    auto& target = isInner ? points_gps_inner : points_gps;
    target.insert(target.end(), newPoints.begin(), newPoints.end());
}

// ============================================================================
// OsmParserThread
// ============================================================================

OsmParserThread::OsmParserThread(QObject* /*parent*/)
    : QObject{nullptr}
    , _workerThread(new QThread())
{
    connect(this, &OsmParserThread::startThread, this, &OsmParserThread::_parseOsmFile);

    this->moveToThread(_workerThread);
    _workerThread->start();
}

OsmParserThread::~OsmParserThread()
{
    _workerThread->quit();
    _workerThread->wait();
    delete _workerThread;
}

void OsmParserThread::start(const QString& filePath)
{
    emit startThread(filePath);
}

void OsmParserThread::_parseOsmFile(const QString& filePath)
{
    _mapBuildings.clear();
    _errorString.clear();

    QString resolvedPath = filePath;
#ifdef Q_OS_UNIX
    if (!QDir::isAbsolutePath(resolvedPath)) {
        resolvedPath = QStringLiteral("/") + filePath;
    }
#endif

    QFileInfo fileInfo(resolvedPath);
    if (!fileInfo.exists() || !fileInfo.isFile()) {
        _errorString = tr("The file does not exist.");
        emit fileParsed(false);
        return;
    }
    const QString suffix = fileInfo.suffix().toLower();
    if (suffix != QStringLiteral("osm") && suffix != QStringLiteral("xml")) {
        _errorString = tr("It is not an .osm or .xml file.");
        emit fileParsed(false);
        return;
    }

    try {
        osmium::io::File inputFile{resolvedPath.toStdString()};
        osmium::io::Reader reader{inputFile, osmium::osm_entity_bits::all};

        OsmBuildingHandler handler(_singleStoreyBuildings, _doubleStoreyLeisure);
        osmium::apply(reader, handler);
        reader.close();

        if (handler.nodes.isEmpty()) {
            _errorString = tr("It holds no OpenStreetMap data.");
            emit fileParsed(false);
            return;
        }
        _mapBuildings = std::move(handler.buildings);
        emit fileParsed(true);
    } catch (const std::exception& e) {
        _errorString = QString::fromUtf8(e.what());
        emit fileParsed(false);
    }
}
