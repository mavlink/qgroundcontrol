#include "OsmParserThread.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QMultiHash>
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

    QMap<qint64, OsmParserThread::BuildingType_t> buildings;

private:
    using NodeIds = QList<qint64>;

    struct Location
    {
        double latitude = 0;
        double longitude = 0;
    };

    /// What the tags of a way or relation say about a building
    struct Tags
    {
        bool isBuilding() const { return building || part || (leisure && !notBuilding); }

        bool hasHeight() const { return (height > 0) || (levels > 0); }

        bool multipolygon = false;
        bool building = false;
        bool notBuilding = false;  ///< building=no
        bool part = false;
        bool leisure = false;
        float height = 0;
        float levels = 0;
        float defaultLevels = 0;  ///< For a building that gives neither
    };

    struct Way
    {
        bool isClosed() const { return (nodeIds.size() > 3) && (nodeIds.first() == nodeIds.last()); }

        NodeIds nodeIds;
        Tags tags;
    };

    /// 0 if the value is not a number of meters or levels
    static float _positiveNumber(QStringView value)
    {
        value = value.trimmed();
        if (value.endsWith(u'm')) {
            value = value.chopped(1).trimmed();
        }
        const float number = value.toFloat();
        return (std::isfinite(number) && (number > 0)) ? number : 0;
    }

    void _readTag(Tags& tags) const
    {
        const QXmlStreamAttributes attributes = _xml.attributes();
        const QStringView key = attributes.value(u"k");
        const QStringView value = attributes.value(u"v");
        if (key == u"type") {
            tags.multipolygon = (value == u"multipolygon");
        } else if (key == u"building:levels") {
            tags.levels = _positiveNumber(value);
        } else if (key == u"height") {
            tags.height = _positiveNumber(value);
        } else if (key == u"building") {
            tags.notBuilding = (value == u"no");
            tags.building = !tags.notBuilding;
            if (tags.building) {
                tags.defaultLevels = _singleStorey.contains(value) ? 1 : 2;
            }
        } else if (key == u"building:part") {
            tags.part = (value != u"no");
        } else if (key == u"leisure" && _doubleStoreyLeisure.contains(value)) {
            tags.leisure = true;
            tags.defaultLevels = std::fmax(tags.defaultLevels, 2.f);
        }
    }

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
        Way way;
        while (_xml.readNextStartElement()) {
            if (_xml.name() == u"nd") {
                way.nodeIds.append(_xml.attributes().value(u"ref").toLongLong());
            } else if (_xml.name() == u"tag") {
                _readTag(way.tags);
            }
            _xml.skipCurrentElement();
        }
        if (id <= 0) {
            return;
        }

        if (way.tags.isBuilding() && way.isClosed()) {
            _addBuilding(id, {way.nodeIds.first(way.nodeIds.size() - 1)}, {}, way.tags);
        }
        _ways.insert(id, way);
    }

    void _readRelation()
    {
        const qint64 id = _xml.attributes().value(u"id").toLongLong();
        Tags tags;
        QList<qint64> outerIds;
        QList<qint64> innerIds;
        while (_xml.readNextStartElement()) {
            const QXmlStreamAttributes attributes = _xml.attributes();
            if (_xml.name() == u"member" && attributes.value(u"type") == u"way") {
                (attributes.value(u"role") == u"inner" ? innerIds : outerIds).append(attributes.value(u"ref").toLongLong());
            } else if (_xml.name() == u"tag") {
                _readTag(tags);
            }
            _xml.skipCurrentElement();
        }
        if ((id <= 0) || !tags.multipolygon) {
            return;
        }

        // Older data has the tags of the building on its outer ways
        Tags outerTags;
        for (const qint64 wayId : std::as_const(outerIds)) {
            const Tags wayTags = _ways.value(wayId).tags;
            outerTags.building = outerTags.building || wayTags.isBuilding();
            outerTags.height = std::fmax(outerTags.height, wayTags.height);
            outerTags.levels = std::fmax(outerTags.levels, wayTags.levels);
            outerTags.defaultLevels = std::fmax(outerTags.defaultLevels, wayTags.defaultLevels);
        }
        if (!tags.isBuilding() && (tags.notBuilding || !outerTags.building)) {
            return;
        }
        if (!tags.hasHeight()) {
            tags.height = outerTags.height;
            tags.levels = outerTags.levels;
        }
        if (tags.defaultLevels == 0) {
            tags.defaultLevels = outerTags.defaultLevels;
        }

        // Relations have ids of their own, which can be the same as those of ways
        if (_addBuilding(-id, _assembleRings(outerIds), _assembleRings(innerIds), tags)) {
            for (const qint64 wayId : std::as_const(outerIds)) {
                if (!_ways.value(wayId).tags.part) {
                    buildings.remove(wayId);
                }
            }
        }
    }

    /// Joins ways that share an end node, in whatever order and direction they are, to rings without their closing
    /// node. Ways that do not close a ring are left out.
    QList<NodeIds> _assembleRings(const QList<qint64>& wayIds) const
    {
        QList<NodeIds> rings;
        QList<NodeIds> openWays;
        QMultiHash<qint64, qsizetype> waysAtNode;
        for (const qint64 wayId : wayIds) {
            const Way way = _ways.value(wayId);
            if (way.isClosed()) {
                rings.append(way.nodeIds.first(way.nodeIds.size() - 1));
            } else if (way.nodeIds.size() > 1) {
                waysAtNode.insert(way.nodeIds.first(), openWays.size());
                waysAtNode.insert(way.nodeIds.last(), openWays.size());
                openWays.append(way.nodeIds);
            }
        }

        QList<bool> used(openWays.size(), false);
        for (qsizetype first = 0; first < openWays.size(); first++) {
            if (used[first]) {
                continue;
            }
            used[first] = true;
            NodeIds path = openWays[first];
            QList<qsizetype> wayStarts{0};  // Where each way begins in the path
            while (!wayStarts.isEmpty()) {
                // Rings can touch in a node: close the ring at the last way that began there
                const qint64 end = path.last();
                const auto ringStart = std::find_if(wayStarts.crbegin(), wayStarts.crend(), [&](qsizetype start) { return path[start] == end; });
                if (ringStart != wayStarts.crend()) {
                    const qsizetype start = *ringStart;
                    rings.append(path.sliced(start, path.size() - 1 - start));
                    wayStarts.resize(std::distance(ringStart, wayStarts.crend()) - 1);
                    path.resize(start + 1);
                    continue;
                }

                const QList<qsizetype> candidates = waysAtNode.values(end);
                const auto next = std::ranges::find_if(candidates, [&used](qsizetype index) { return !used[index]; });
                if (next == candidates.cend()) {
                    path.resize(wayStarts.takeLast() + 1);
                    continue;
                }
                used[*next] = true;
                NodeIds nodeIds = openWays[*next];
                if (nodeIds.first() != end) {
                    std::ranges::reverse(nodeIds);
                }
                wayStarts.append(path.size() - 1);
                nodeIds.removeFirst();
                path.append(nodeIds);
            }
        }
        return rings;
    }

    QList<OsmParserThread::Ring> _coordinates(const QList<NodeIds>& rings) const
    {
        QList<OsmParserThread::Ring> result;
        for (const NodeIds& nodeIds : rings) {
            OsmParserThread::Ring ring;
            for (const qint64 nodeId : nodeIds) {
                const auto node = _nodes.constFind(nodeId);
                if (node != _nodes.constEnd()) {
                    ring.append(QGeoCoordinate(node->latitude, node->longitude, 0));
                }
            }
            if (ring.size() > 2) {
                result.append(ring);
            }
        }
        return result;
    }

    bool _addBuilding(qint64 id, const QList<NodeIds>& outlines, const QList<NodeIds>& holes, const Tags& tags)
    {
        const OsmParserThread::BuildingType_t building{
            .outlines = _coordinates(outlines),
            .holes = _coordinates(holes),
            .height = tags.height,
            .levels = tags.hasHeight() ? tags.levels : tags.defaultLevels,
        };
        if (building.outlines.isEmpty() || ((building.height <= 0) && (building.levels <= 0))) {
            return false;
        }
        buildings.insert(id, building);
        return true;
    }

    QXmlStreamReader _xml;
    QHash<qint64, Location> _nodes;
    QHash<qint64, Way> _ways;
    const QStringList& _singleStorey;
    const QStringList& _doubleStoreyLeisure;
};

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
