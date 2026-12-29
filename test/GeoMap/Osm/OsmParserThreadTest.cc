#include "OsmParserThreadTest.h"

#include <QtCore/QFile>
#include <QtTest/QSignalSpy>

#include "FileFixtures.h"
#include "OsmParserThread.h"

void OsmParserThreadTest::_testParseValidOsmFile()
{
    OsmParserThread thread;
    QSignalSpy spy(&thread, &OsmParserThread::fileParsed);

    const QByteArray osmXml =
        "<?xml version='1.0' encoding='UTF-8'?>\n"
        "<osm version='0.6'>\n"
        "  <bounds minlat='47.3970' minlon='8.5440' maxlat='47.3980' maxlon='8.5460'/>\n"
        "  <node id='1' lat='47.3975' lon='8.5450'/>\n"
        "  <node id='2' lat='47.3975' lon='8.5455'/>\n"
        "  <node id='3' lat='47.3978' lon='8.5455'/>\n"
        "  <node id='4' lat='47.3978' lon='8.5450'/>\n"
        "  <node id='5' visible='false'/>\n"
        "  <node id='6' lat='95' lon='8.5450'/>\n"
        "  <way id='100'>\n"
        "    <nd ref='1'/>\n"
        "    <nd ref='2'/>\n"
        "    <nd ref='3'/>\n"
        "    <nd ref='4'/>\n"
        "    <nd ref='5'/>\n"
        "    <nd ref='6'/>\n"
        "    <nd ref='1'/>\n"
        "    <tag k='building' v='yes'/>\n"
        "    <tag k='building:levels' v='3'/>\n"
        "  </way>\n"
        "</osm>\n";

    // Call parseOsmFile directly on the thread object to avoid needing a running event loop
    thread._parseOsmFile(writeTempFile(QStringLiteral("valid.osm"), osmXml));

    QCOMPARE(spy.count(), 1);
    QVERIFY(spy.first().at(0).toBool());
    // Without the deleted node and the one with an impossible location
    QCOMPARE(thread.mapBuildings().value(100).outlines.value(0).size(), 4);
}

void OsmParserThreadTest::_testParseInvalidFile()
{
    OsmParserThread thread;
    QSignalSpy spy(&thread, &OsmParserThread::fileParsed);

    // Non-existent path (strip leading slash since parseOsmFile adds one on unix)
    thread._parseOsmFile("nonexistent_path_12345.osm");

    QCOMPARE(spy.count(), 1);
    QVERIFY(!spy.first().at(0).toBool());
}

void OsmParserThreadTest::_testParseMalformedFile_data()
{
    QTest::addColumn<QByteArray>("contents");

    QTest::newRow("empty") << QByteArray();
    // Breaks off after a complete node, which must not be kept
    QTest::newRow("truncated") << QByteArray(
        "<?xml version='1.0' encoding='UTF-8'?>\n"
        "<osm version='0.6'>\n"
        "  <node id='1' lat='47.3975' lon='8.5450'/>\n"
        "  <way id='100'>\n"
        "    <nd ref='1'");
}

void OsmParserThreadTest::_testParseMalformedFile()
{
    QFETCH(const QByteArray, contents);

    OsmParserThread thread;
    QSignalSpy spy(&thread, &OsmParserThread::fileParsed);

    thread._parseOsmFile(writeTempFile(QStringLiteral("malformed.osm"), contents));

    QCOMPARE(spy.count(), 1);
    QVERIFY(!spy.first().at(0).toBool());
    QVERIFY(thread.mapBuildings().isEmpty());
}

void OsmParserThreadTest::_testBuildings_data()
{
    QTest::addColumn<QByteArray>("elements");
    QTest::addColumn<QList<int>>("outlineSizes");  // Of all buildings. Empty: none
    QTest::addColumn<QList<int>>("holeSizes");
    QTest::addColumn<float>("height");             // Of the last building
    QTest::addColumn<float>("levels");

    // Nodes 1 to 4 are a square, 5 to 7 a courtyard in it, and 8 to 10 make another square with node 3
    const auto way = [](int id, const QList<int>& nodeIds, const QByteArray& tags = {}) {
        QByteArray element = "<way id='" + QByteArray::number(id) + "'>";
        for (const int nodeId : nodeIds) {
            element += "<nd ref='" + QByteArray::number(nodeId) + "'/>";
        }
        return element + tags + "</way>";
    };
    const auto relation = [](const QList<int>& outerIds, const QList<int>& innerIds, const QByteArray& tags) {
        QByteArray element = "<relation id='100'><tag k='type' v='multipolygon'/>";
        for (const int wayId : outerIds) {
            element += "<member type='way' role='outer' ref='" + QByteArray::number(wayId) + "'/>";
        }
        for (const int wayId : innerIds) {
            element += "<member type='way' role='inner' ref='" + QByteArray::number(wayId) + "'/>";
        }
        return element + tags + "</relation>";
    };
    const auto tag = [](const QByteArray& key, const QByteArray& value) { return "<tag k='" + key + "' v='" + value + "'/>"; };
    const QByteArray building = tag("building", "yes");
    const QList<int> square{1, 2, 3, 4, 1};
    const QList<int> courtyard{5, 6, 7, 5};
    const QList<int> none;

    QTest::newRow("no height") << way(1, square, building) << QList<int>{4} << none << 0.f << 2.f;
    QTest::newRow("height with a unit") << way(1, square, building + tag("height", "39 m")) << QList<int>{4} << none << 39.f << 0.f;
    QTest::newRow("height that is no number") << way(1, square, building + tag("height", "tall")) << QList<int>{4} << none << 0.f << 2.f;
    QTest::newRow("height before building") << way(1, square, tag("height", "39") + building) << QList<int>{4} << none << 39.f << 0.f;
    QTest::newRow("stadium") << way(1, square, tag("leisure", "stadium")) << QList<int>{4} << none << 0.f << 2.f;
    QTest::newRow("building part") << way(1, square, tag("building:part", "yes") + tag("height", "7")) << QList<int>{4} << none << 7.f << 0.f;
    QTest::newRow("building part without height") << way(1, square, tag("building:part", "yes")) << none << none << 0.f << 0.f;
    QTest::newRow("fence") << way(1, {1, 2, 3}, tag("barrier", "fence") + tag("height", "2")) << none << none << 0.f << 0.f;
    QTest::newRow("closed fence") << way(1, square, tag("barrier", "fence") + tag("height", "2")) << none << none << 0.f << 0.f;
    QTest::newRow("open building") << way(1, {1, 2, 3, 4}, building) << none << none << 0.f << 0.f;
    QTest::newRow("building=no") << way(1, square, tag("building", "no") + tag("height", "2")) << none << none << 0.f << 0.f;

    const QByteArray rings = way(1, square) + way(2, courtyard);
    QTest::newRow("courtyard") << (rings + relation({1}, {2}, building)) << QList<int>{4} << QList<int>{3} << 0.f << 2.f;
    QTest::newRow("relation height") << (way(1, square, building) + relation({1}, {}, building + tag("height", "39"))) << QList<int>{4} << none << 39.f << 0.f;
    QTest::newRow("relation levels") << (way(1, square, building + tag("height", "6")) + relation({1}, {}, building + tag("building:levels", "13"))) << QList<int>{4} << none << 0.f
                                     << 13.f;
    QTest::newRow("height of outer way") << (way(1, square, tag("height", "6")) + relation({1}, {}, building)) << QList<int>{4} << none << 6.f << 0.f;
    QTest::newRow("tags on outer way") << (way(1, square, building + tag("height", "6")) + way(2, courtyard) + relation({1}, {2}, {})) << QList<int>{4} << QList<int>{3} << 6.f
                                       << 0.f;
    QTest::newRow("building in courtyard") << (way(1, square) + way(2, courtyard, building + tag("height", "3")) + relation({1}, {2}, building)) << QList<int>{4, 3}
                                           << QList<int>{3} << 3.f << 0.f;
    QTest::newRow("meadow") << (rings + relation({1}, {2}, tag("landuse", "meadow") + tag("height", "1"))) << none << none << 0.f << 0.f;

    const QByteArray sides = way(1, {1, 2}) + way(2, {4, 3}) + way(3, {3, 2}) + way(4, {4, 1});
    QTest::newRow("split outline") << (sides + relation({1, 2, 3, 4}, {}, building)) << QList<int>{4} << none << 0.f << 2.f;
    QTest::newRow("split outline and courtyard") << (sides + way(5, {5, 6}) + way(6, {5, 7, 6}) + relation({4, 2, 1, 3}, {5, 6}, building)) << QList<int>{4} << QList<int>{3} << 0.f
                                                 << 2.f;
    QTest::newRow("outlines that touch") << (way(1, {2, 1, 4}) + way(2, {4, 3}) + way(3, {3, 2}) + way(4, {8, 3}) + way(5, {3, 10, 9}) + way(6, {9, 8}) +
                                             relation({1, 2, 3, 4, 5, 6}, {}, building))
                                         << QList<int>{4, 4} << none << 0.f << 2.f;
    QTest::newRow("outline with a dead end") << (sides + way(5, {2, 5}) + relation({1, 5, 2, 3, 4}, {}, building)) << QList<int>{4} << none << 0.f << 2.f;
    QTest::newRow("outline with a gap") << (sides + relation({1, 2, 3}, {}, building)) << none << none << 0.f << 0.f;
}

void OsmParserThreadTest::_testBuildings()
{
    QFETCH(const QByteArray, elements);
    QFETCH(const QList<int>, outlineSizes);
    QFETCH(const QList<int>, holeSizes);
    QFETCH(const float, height);
    QFETCH(const float, levels);

    const QByteArray nodes =
        "<node id='1' lat='47.0' lon='8.0'/><node id='2' lat='47.0' lon='8.4'/><node id='3' lat='47.4' lon='8.4'/><node id='4' lat='47.4' lon='8.0'/>"
        "<node id='5' lat='47.1' lon='8.1'/><node id='6' lat='47.1' lon='8.3'/><node id='7' lat='47.3' lon='8.2'/>"
        "<node id='8' lat='47.4' lon='8.8'/><node id='9' lat='47.8' lon='8.8'/><node id='10' lat='47.8' lon='8.4'/>";
    OsmParserThread thread;
    thread._parseOsmFile(writeTempFile(QStringLiteral("buildings.osm"), "<osm version='0.6'>" + nodes + elements + "</osm>"));
    QCOMPARE(thread.errorString(), QString());

    QList<int> actualOutlineSizes;
    QList<int> actualHoleSizes;
    for (const OsmParserThread::BuildingType_t& building : thread.mapBuildings()) {
        for (const OsmParserThread::Ring& outline : building.outlines) {
            actualOutlineSizes.append(static_cast<int>(outline.size()));
        }
        for (const OsmParserThread::Ring& hole : building.holes) {
            actualHoleSizes.append(static_cast<int>(hole.size()));
        }
    }
    QCOMPARE(actualOutlineSizes, outlineSizes);
    QCOMPARE(actualHoleSizes, holeSizes);
    if (!outlineSizes.isEmpty()) {
        QCOMPARE(thread.mapBuildings().last().height, height);
        QCOMPARE(thread.mapBuildings().last().levels, levels);
    }
}

void OsmParserThreadTest::_testParseMultipleBuildings()
{
    const QString absolutePath = writeTempFile(QStringLiteral("multi.osm"), TestFixtures::readFile(QStringLiteral(":/unittest/test_buildings.osm")));
    QVERIFY(!absolutePath.isEmpty());
    OsmParserThread thread;
    QSignalSpy spy(&thread, &OsmParserThread::fileParsed);
    thread._parseOsmFile(absolutePath);

    QCOMPARE(spy.count(), 1);
    QVERIFY(spy.first().at(0).toBool());

    // Ways 200 and 201 are the outline and the courtyard of relation 300
    const auto& buildings = thread.mapBuildings();
    QCOMPARE(buildings.keys(), QList<qint64>({-300, 100, 101, 102}));

    // Building A (way 100): 3 levels
    QVERIFY(buildings.contains(100));
    QCOMPARE(buildings.value(100).levels, 3.0f);
    QCOMPARE(buildings.value(100).height, 0.0f);

    // Building B (way 101): height=12
    QVERIFY(buildings.contains(101));
    QCOMPARE(buildings.value(101).height, 12.0f);

    // Building C (way 102): bungalow = 1 level
    QVERIFY(buildings.contains(102));
    QCOMPARE(buildings.value(102).levels, 1.0f);

    QFile::remove(absolutePath);
}

void OsmParserThreadTest::_testParseMultipolygonRelation()
{
    const QString absolutePath = writeTempFile(QStringLiteral("mpoly.osm"), TestFixtures::readFile(QStringLiteral(":/unittest/test_buildings.osm")));
    QVERIFY(!absolutePath.isEmpty());
    OsmParserThread thread;
    QSignalSpy spy(&thread, &OsmParserThread::fileParsed);
    thread._parseOsmFile(absolutePath);

    QCOMPARE(spy.count(), 1);
    QVERIFY(spy.first().at(0).toBool());

    const auto& buildings = thread.mapBuildings();

    const auto& merged = buildings.value(-300);
    QCOMPARE(merged.outlines.size(), 1);
    QCOMPARE(merged.holes.size(), 1);
    // From way 200
    QCOMPARE(merged.levels, 5.0f);

    QFile::remove(absolutePath);
}

void OsmParserThreadTest::_benchmarkParseOsmFile()
{
    const QString absolutePath = writeTempFile(QStringLiteral("bench.osm"), TestFixtures::readFile(QStringLiteral(":/unittest/map_sim_small.osm")));
    QVERIFY(!absolutePath.isEmpty());
    QBENCHMARK
    {
        OsmParserThread thread;
        thread._parseOsmFile(absolutePath);
    }

    QFile::remove(absolutePath);
}

UT_REGISTER_TEST_LIGHTWEIGHT(OsmParserThreadTest)
