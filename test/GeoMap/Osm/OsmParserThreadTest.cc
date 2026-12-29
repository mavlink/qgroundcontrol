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
    QCOMPARE(thread.mapBuildings().value(100).points_gps.size(), size_t{5});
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

void OsmParserThreadTest::_testBuildingTypeAppend()
{
    OsmParserThread::BuildingType_t building;

    std::vector<QGeoCoordinate> outerPoints = {QGeoCoordinate(47.0, 8.0), QGeoCoordinate(47.1, 8.1)};
    std::vector<QGeoCoordinate> innerPoints = {QGeoCoordinate(47.05, 8.05)};

    building.append(outerPoints, false);
    QCOMPARE(static_cast<int>(building.points_gps.size()), 2);
    QCOMPARE(static_cast<int>(building.points_gps_inner.size()), 0);

    building.append(innerPoints, true);
    QCOMPARE(static_cast<int>(building.points_gps_inner.size()), 1);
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

    // After relation merging: ways 100, 101, 102 remain as individual buildings.
    // Way 200 is merged with 201 into the relation building (keyed on 200).
    // Way 201 is removed as a standalone entry.
    // So: 100, 101, 102, 200 = 4 buildings (201 merged into 200 by the relation).
    const auto& buildings = thread.mapBuildings();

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

    // The relation merges way 200 (outer) with way 201 (inner).
    // Way 201 should be removed as standalone; merged building keyed on 200.
    QVERIFY(buildings.contains(200));
    QVERIFY(!buildings.contains(201));

    const auto& merged = buildings.value(200);

    // Outer ring has 5 points (closed polygon), inner has 5 points
    QVERIFY(!merged.points_gps.empty());
    QVERIFY(!merged.points_gps_inner.empty());

    // Levels from relation: max of way 200 (5) and way 201 (0) = 5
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
