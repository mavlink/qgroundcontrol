#include "OsmBuildingsTest.h"

#include <algorithm>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>

#include "AppSettings.h"
#include "BuildingTile.h"
#include "Fact.h"
#include "FileFixtures.h"
#include "FlyViewSettings.h"
#include "OsmBuildings.h"
#include "SettingsManager.h"

namespace {

FlyViewSettings* settings()
{
    return SettingsManager::instance()->flyViewSettings();
}

QList<BuildingTile::Vertex> verticesOf(const OsmBuildings& buildings)
{
    QList<BuildingTile::Vertex> vertices;
    for (const QVariant& tile : buildings.tiles()) {
        const QByteArray data = tile.value<BuildingTile>().vertexData();
        const auto* const first = reinterpret_cast<const BuildingTile::Vertex*>(data.constData());
        vertices.append(QList<BuildingTile::Vertex>(first, first + (data.size() / qsizetype(sizeof(BuildingTile::Vertex)))));
    }
    return vertices;
}

qsizetype buildingCount(const OsmBuildings& buildings)
{
    qsizetype count = 0;
    for (const QVariant& tile : buildings.tiles()) {
        count += tile.value<BuildingTile>().buildings().size();
    }
    return count;
}

float highestRoof(const OsmBuildings& buildings)
{
    float highest = 0.f;
    for (const BuildingTile::Vertex& vertex : verticesOf(buildings)) {
        highest = std::max(highest, vertex.z);
    }
    return highest;
}

}  // namespace

void OsmBuildingsTest::_followsFileSetting()
{
    OsmBuildings buildings;
    QVERIFY(buildings.tiles().isEmpty());

    const QString filePath = writeTempFile(QStringLiteral("buildings.osm"), TestFixtures::readFile(QStringLiteral(":/unittest/test_buildings.osm")));
    settings()->osmFilePath()->setRawValue(filePath);
    QTRY_COMPARE_WITH_TIMEOUT(buildingCount(buildings), 4, TestTimeout::mediumMs());

    settings()->osmFilePath()->setRawValue(QString());
    QVERIFY(buildings.tiles().isEmpty());

    // Cleared again while the file is still loading
    settings()->osmFilePath()->setRawValue(filePath);
    settings()->osmFilePath()->setRawValue(QString());
    settings()->osmFilePath()->setRawValue(filePath);
    QVERIFY(buildings.tiles().isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(buildingCount(buildings), 4, TestTimeout::mediumMs());
}

void OsmBuildingsTest::_usesLevelHeight()
{
    settings()->buildingLevelHeight()->setRawValue(3);
    settings()->osmFilePath()->setRawValue(writeTempFile(QStringLiteral("buildings.osm"), TestFixtures::readFile(QStringLiteral(":/unittest/test_buildings.osm"))));
    OsmBuildings buildings;
    // The highest building has 5 levels
    QTRY_COMPARE_WITH_TIMEOUT(highestRoof(buildings), 15.f, TestTimeout::mediumMs());

    settings()->buildingLevelHeight()->setRawValue(4);
    QCOMPARE(highestRoof(buildings), 20.f);
}

void OsmBuildingsTest::_keepsEveryCourtyard()
{
    settings()->osmFilePath()->setRawValue(writeTempFile(
        QStringLiteral("courtyards.osm"),
        "<?xml version='1.0' encoding='UTF-8'?>\n"
        "<osm version='0.6'>\n"
        "  <node id='1' lat='47.3970' lon='8.5440'/>\n"
        "  <node id='2' lat='47.3970' lon='8.5460'/>\n"
        "  <node id='3' lat='47.3980' lon='8.5460'/>\n"
        "  <node id='4' lat='47.3980' lon='8.5440'/>\n"
        "  <node id='5' lat='47.3974' lon='8.5444'/>\n"
        "  <node id='6' lat='47.3974' lon='8.5448'/>\n"
        "  <node id='7' lat='47.3976' lon='8.5446'/>\n"
        "  <node id='8' lat='47.3974' lon='8.5452'/>\n"
        "  <node id='9' lat='47.3974' lon='8.5456'/>\n"
        "  <node id='10' lat='47.3976' lon='8.5454'/>\n"
        "  <way id='100'><nd ref='1'/><nd ref='2'/><nd ref='3'/><nd ref='4'/><nd ref='1'/></way>\n"
        "  <way id='101'><nd ref='5'/><nd ref='6'/><nd ref='7'/><nd ref='5'/></way>\n"
        "  <way id='102'><nd ref='8'/><nd ref='9'/><nd ref='10'/><nd ref='8'/></way>\n"
        "  <relation id='200'>\n"
        "    <member type='way' ref='100' role='outer'/>\n"
        "    <member type='way' ref='101' role='inner'/>\n"
        "    <member type='way' ref='102' role='inner'/>\n"
        "    <tag k='type' v='multipolygon'/>\n"
        "    <tag k='building' v='yes'/>\n"
        "  </relation>\n"
        "</osm>\n"));
    OsmBuildings buildings;
    QTRY_COMPARE_WITH_TIMEOUT(buildingCount(buildings), 1, TestTimeout::mediumMs());

    // Two triangles for each of the 4 outer and 2 * 3 courtyard walls
    const QList<BuildingTile::Vertex> vertices = verticesOf(buildings);
    QCOMPARE(std::ranges::count_if(vertices, [](const BuildingTile::Vertex& vertex) { return vertex.normalZ == 0.f; }), 10 * 6);
}

void OsmBuildingsTest::_findsMovedFile()
{
    // As after an update of the app on iOS
    const QString fileName = QStringLiteral("OsmBuildingsTest.osm");
    const QString missionPath = QDir(SettingsManager::instance()->appSettings()->missionSavePath()).filePath(fileName);
    QVERIFY(TestFixtures::writeFile(missionPath, TestFixtures::readFile(QStringLiteral(":/unittest/test_buildings.osm"))));
    const auto removeFile = qScopeGuard([&missionPath] { QFile::remove(missionPath); });

    settings()->osmFilePath()->setRawValue(tempFilePath(fileName));
    OsmBuildings buildings;
    QTRY_COMPARE_WITH_TIMEOUT(buildingCount(buildings), 4, TestTimeout::mediumMs());
}

void OsmBuildingsTest::_reportsFileWithoutBuildings_data()
{
    QTest::addColumn<QString>("fileName");
    QTest::addColumn<QByteArray>("content");  // Null: no file
    QTest::addColumn<QString>("message");

    QTest::newRow("missing") << "missing.osm" << QByteArray() << "does not exist";
    QTest::newRow("other type") << "buildings.txt" << QByteArray("text") << "not an .osm or .xml file";
    QTest::newRow("not XML") << "broken.osm" << QByteArray("text") << "Could not load the 3D buildings from broken.osm";
    QTest::newRow("no data") << "empty.osm" << QByteArray(R"(<osm version="0.6"></osm>)") << "no OpenStreetMap data";
    QTest::newRow("no buildings") << "roads.osm" << QByteArray(R"(<osm version="0.6"><node id="1" lat="47" lon="8"/></osm>)") << "There are no buildings in roads.osm";
}

void OsmBuildingsTest::_reportsFileWithoutBuildings()
{
    QFETCH(const QString, fileName);
    QFETCH(const QByteArray, content);
    QFETCH(const QString, message);

    const QString filePath = content.isNull() ? tempFilePath(fileName) : writeTempFile(fileName, content);
    expectAppMessage(QRegularExpression(QRegularExpression::escape(message)));
    settings()->osmFilePath()->setRawValue(filePath);
    OsmBuildings buildings;
    QTRY_VERIFY_WITH_TIMEOUT(!capturedLogMessages().isEmpty(), TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QVERIFY(buildings.tiles().isEmpty());
}

UT_REGISTER_TEST(OsmBuildingsTest)
