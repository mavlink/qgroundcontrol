#include "TerrainProtocolHandlerTest.h"

#include <algorithm>
#include <cmath>

#include <QtPositioning/QGeoCoordinate>

#include "BaseClasses/TerrainTest.h"
#include "MAVLinkLib.h"
#include "MockLink.h"
#include "TerrainElevation.h"

void TerrainProtocolHandlerTest::_testTerrainDataForARequestedBlock()
{
    QVERIFY(vehicle());

    // A request whose block of 4 x 4 heights lies on the flank of the hill, where the height
    // changes northward and eastward
    constexpr uint16_t gridSpacing = 30;
    constexpr int blockRow = 1;
    constexpr int blockColumn = 2;
    constexpr uint8_t gridBit = (blockRow * 8) + blockColumn;
    const QGeoCoordinate hillTop = UnitTestTerrainData::hillRegion.center();
    const QGeoCoordinate nearCorner = hillTop.atDistanceAndAzimuth(200, 180).atDistanceAndAzimuth(400, 270);
    const int32_t requestLat = static_cast<int32_t>(std::lround(nearCorner.latitude() * 1e7));
    const int32_t requestLon = static_cast<int32_t>(std::lround(nearCorner.longitude() * 1e7));
    const QGeoCoordinate corner(requestLat / 1e7, requestLon / 1e7);

    // Where each height is taken: east and then north of the corner by blocks of four, then by
    // single grid points. This is not where ArduPilot takes the points to be when the request is
    // far north of a whole degree of latitude (#15252): a change of these positions is expected
    // to change this test.
    const QGeoCoordinate blockCorner = corner.atDistanceAndAzimuth(gridSpacing * 4 * blockColumn, 90)
                                           .atDistanceAndAzimuth(gridSpacing * 4 * blockRow, 0);
    QList<QGeoCoordinate> gridPoints;
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 4; column++) {
            gridPoints.append(
                blockCorner.atDistanceAndAzimuth(gridSpacing * column, 90).atDistanceAndAzimuth(gridSpacing * row, 0));
        }
    }

    std::optional<TerrainHeights> terrain;
    QTRY_VERIFY_WITH_TIMEOUT((terrain = TerrainElevation::instance()->heightsIfLoaded(gridPoints)).has_value(),
                             TestTimeout::mediumMs());
    QVERIFY(terrain->ok());
    const QList<double> heights = terrain->heights;
    // On the hill, with heights that tell rows from columns and rounding from truncation
    QVERIFY(heights[0] > 300.0);
    QVERIFY(qRound(heights[0]) != qRound(heights[1]));
    QVERIFY(qRound(heights[0]) != qRound(heights[4]));
    QVERIFY(std::ranges::any_of(heights, [](double height) { return (height - std::floor(height)) >= 0.5; }));

    mockLink()->clearReceivedMavlinkMessageCounts();
    mavlink_message_t request{};
    (void) mavlink_msg_terrain_request_pack(static_cast<uint8_t>(mockLink()->vehicleId()), MAV_COMP_ID_AUTOPILOT1,
                                            &request, requestLat, requestLon, gridSpacing, 1ull << gridBit);
    mockLink()->respondWithMavlinkMessage(request);
    QVERIFY_TRUE_WAIT(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_TERRAIN_DATA) == 1,
                      TestTimeout::mediumMs());

    mavlink_message_t message{};
    QVERIFY(mockLink()->lastReceivedMavlinkMessage(MAVLINK_MSG_ID_TERRAIN_DATA, message));
    mavlink_terrain_data_t data{};
    mavlink_msg_terrain_data_decode(&message, &data);

    // The vehicle matches the data to its request by these
    QCOMPARE(data.lat, requestLat);
    QCOMPARE(data.lon, requestLon);
    QCOMPARE(data.grid_spacing, gridSpacing);
    QCOMPARE(data.gridbit, gridBit);

    // Row by row from the south, each from the west, in whole meters: the nearest, since the
    // meter below would report the ground low
    for (int i = 0; i < 16; i++) {
        QVERIFY2(data.data[i] == qRound(heights[i]),
                 qPrintable(QStringLiteral("height %1: sent %2 for %3").arg(i).arg(data.data[i]).arg(heights[i])));
    }
}

UT_REGISTER_TEST(TerrainProtocolHandlerTest, TestLabel::Integration, TestLabel::Vehicle, TestLabel::Terrain)
