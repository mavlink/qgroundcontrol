#include "OsmParserThread.h"

#include <cmath>
#include <utility>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QThread>
#include <QtCore/QXmlStreamReader>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(OsmParserThreadLog, "GeoMap.OsmParserThread")

// ============================================================================
// OsmBuildingReader — reads the buildings of an OSM XML file
// ============================================================================

/// Relies on the order that OSM files have: the nodes, then the ways, then the relations
class OsmBuildingReader
{
public:
    OsmBuildingReader(QIODevice* device, const QStringList& singleStorey, const QStringList& doubleStoreyLeisure)
        : _xml(device)
        , _singleStorey(singleStorey)
        , _doubleStoreyLeisure(doubleStoreyLeisure)
    {}

    /// Returns false if the file is not valid XML, or breaks off
    bool read()
    {
        if (_xml.readNextStartElement()) {
            while (_xml.readNextStartElement()) {
                if (_xml.name() == u"node") {
                    _readNode();
                } else if (_xml.name() == u"way") {
                    _readWay();
                } else if (_xml.name() == u"relation") {
                    _readRelation();
                } else {
                    _xml.skipCurrentElement();
                }
            }
        }
        return !_xml.hasError();
    }

    QString errorString() const { return _xml.errorString(); }

    bool hasNodes() const { return !_nodes.isEmpty(); }

    QMap<uint64_t, OsmParserThread::BuildingType_t> buildings;

private:
    struct Location
    {
        double latitude = 0;
        double longitude = 0;
    };

    void _readNode()
    {
        const QXmlStreamAttributes attributes = _xml.attributes();
        const qint64 id = attributes.value(u"id").toLongLong();
        bool latitudeOk = false;
        bool longitudeOk = false;
        const Location location{attributes.value(u"lat").toDouble(&latitudeOk), attributes.value(u"lon").toDouble(&longitudeOk)};
        // A deleted node has no location
        if ((id > 0) && latitudeOk && longitudeOk && QGeoCoordinate(location.latitude, location.longitude).isValid()) {
            _nodes.insert(id, location);
        }
        _xml.skipCurrentElement();
    }

    void _readWay()
    {
        const qint64 id = _xml.attributes().value(u"id").toLongLong();
        OsmParserThread::BuildingType_t building;
        while (_xml.readNextStartElement()) {
            const QXmlStreamAttributes attributes = _xml.attributes();
            if (_xml.name() == u"nd") {
                const auto node = _nodes.constFind(attributes.value(u"ref").toLongLong());
                if (node != _nodes.constEnd()) {
                    building.points_gps.emplace_back(node->latitude, node->longitude, 0);
                }
            } else if (_xml.name() == u"tag") {
                const QStringView key = attributes.value(u"k");
                const QStringView value = attributes.value(u"v");
                if (key == u"building:levels") {
                    building.levels = value.toFloat();
                } else if (key == u"height") {
                    building.height = value.toFloat();
                } else if (key == u"building" && building.levels == 0 && building.height == 0) {
                    building.levels = _singleStorey.contains(value) ? 1 : 2;
                } else if (key == u"leisure" && building.levels == 0 && building.height == 0 && _doubleStoreyLeisure.contains(value)) {
                    building.levels = 2;
                }
            }
            _xml.skipCurrentElement();
        }

        if ((id != 0) && (building.points_gps.size() > 2)) {
            buildings.insert(static_cast<uint64_t>(id), building);
        }
    }

    void _readRelation()
    {
        const qint64 id = _xml.attributes().value(u"id").toLongLong();
        OsmParserThread::BuildingType_t building;
        QList<uint64_t> memberIds;
        bool isBuilding = false;
        bool isMultipolygon = false;
        while (_xml.readNextStartElement()) {
            const QXmlStreamAttributes attributes = _xml.attributes();
            if (_xml.name() == u"member" && attributes.value(u"type") == u"way") {
                const uint64_t memberId = static_cast<uint64_t>(attributes.value(u"ref").toLongLong());
                const auto member = buildings.constFind(memberId);
                if (member != buildings.constEnd()) {
                    building.append(member->points_gps, attributes.value(u"role") == u"inner");
                    building.levels = std::fmax(building.levels, member->levels);
                    building.height = std::fmax(building.height, member->height);
                    memberIds.append(memberId);
                }
            } else if (_xml.name() == u"tag") {
                const QStringView key = attributes.value(u"k");
                if (key == u"type") {
                    isMultipolygon = isMultipolygon || (attributes.value(u"v") == u"multipolygon");
                } else if (key == u"building") {
                    isBuilding = true;
                }
            }
            _xml.skipCurrentElement();
        }

        if (isBuilding && building.height == 0 && building.levels == 0) {
            building.levels = 2;
        }
        if ((id != 0) && isMultipolygon && !memberIds.isEmpty()) {
            for (const uint64_t memberId : std::as_const(memberIds)) {
                buildings.remove(memberId);
            }
            buildings.insert(memberIds.first(), building);
        }
    }

    QXmlStreamReader _xml;
    QHash<qint64, Location> _nodes;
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

    QFile file(resolvedPath);
    if (!file.open(QIODevice::ReadOnly)) {
        _errorString = file.errorString();
        emit fileParsed(false);
        return;
    }
    OsmBuildingReader reader(&file, _singleStoreyBuildings, _doubleStoreyLeisure);
    if (!reader.read()) {
        _errorString = reader.errorString();
        emit fileParsed(false);
        return;
    }
    if (!reader.hasNodes()) {
        _errorString = tr("It holds no OpenStreetMap data.");
        emit fileParsed(false);
        return;
    }
    _mapBuildings = std::move(reader.buildings);
    emit fileParsed(true);
}
