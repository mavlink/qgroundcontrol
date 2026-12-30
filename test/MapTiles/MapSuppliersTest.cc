#include "MapSuppliersTest.h"

#include <QtPositioning/QGeoCoordinate>
#include <QtTest/QSignalSpy>

#include "Fixtures/CannedNetwork.h"
#include "ManualScheduler.h"
#include "MapSuppliers.h"

namespace {

const QUrl kListUrl(QStringLiteral("https://list.example/World_Imagery"));
constexpr QSizeF kViewportSize(800, 600);

/// As Esri sends it, with a byte order mark. The boxes are south, west, north, east.
const QByteArray kList = QByteArrayLiteral("\xEF\xBB\xBF") + QByteArrayLiteral(R"({"contributors":[
    {"attribution":"Globe","coverageAreas":[{"zoomMax":13,"zoomMin":0,"score":50,"bbox":[-85,-180,85,180]}]},
    {"attribution":"City","coverageAreas":[{"zoomMax":19,"zoomMin":12,"score":60,"bbox":[47,8,48,9]}]},
    {"attribution":"Country","coverageAreas":[{"zoomMax":19,"zoomMin":12,"score":70,"bbox":[45,5,48,11]},
                                              {"zoomMax":19,"zoomMin":12,"score":10,"bbox":[45,5,48,11]}]},
    {"attribution":"Date Line","coverageAreas":[{"zoomMax":19,"zoomMin":14,"score":60,"bbox":[-20,175,-10,180]}]}
]})");

}  // namespace

void MapSuppliersTest::_testSuppliersOfTheViewAreNamed_data()
{
    QTest::addColumn<QGeoCoordinate>("center");
    QTest::addColumn<double>("zoomLevel");
    QTest::addColumn<QStringList>("suppliers");

    const QGeoCoordinate city(47.5, 8.5);
    QTest::newRow("far out") << city << 5. << QStringList{QStringLiteral("Globe")};
    QTest::newRow("the best score first") << city << 13. << QStringList{QStringLiteral("Country"), QStringLiteral("City"), QStringLiteral("Globe")};
    QTest::newRow("close in") << city << 16. << QStringList{QStringLiteral("Country"), QStringLiteral("City")};
    QTest::newRow("outside the city") << QGeoCoordinate(46., 6.) << 16. << QStringList{QStringLiteral("Country")};
    QTest::newRow("at the edge of the view") << QGeoCoordinate(47.5, 7.995) << 16. << QStringList{QStringLiteral("Country"), QStringLiteral("City")};
    // The map shows coarser tiles there
    QTest::newRow("closer than anyone has data") << QGeoCoordinate(0., 0.) << 18. << QStringList{QStringLiteral("Globe")};
    QTest::newRow("across the date line") << QGeoCoordinate(-15., -179.999) << 16. << QStringList{QStringLiteral("Date Line")};
}

void MapSuppliersTest::_testSuppliersOfTheViewAreNamed()
{
    QFETCH(QGeoCoordinate, center);
    QFETCH(double, zoomLevel);
    QFETCH(QStringList, suppliers);

    CannedNetworkAccessManager server;
    server.body = kList;
    MapSuppliers mapSuppliers;
    mapSuppliers.setNetworkManager(&server);
    QSignalSpy fetchedSpy(&mapSuppliers, &MapSuppliers::listFetched);

    QVERIFY(mapSuppliers.suppliersAt(kListUrl, center, zoomLevel, kViewportSize).isEmpty());
    // While it is on its way
    QVERIFY(mapSuppliers.suppliersAt(kListUrl, center, zoomLevel, kViewportSize).isEmpty());
    QVERIFY(fetchedSpy.wait(TestTimeout::mediumMs()));
    QCOMPARE(mapSuppliers.suppliersAt(kListUrl, center, zoomLevel, kViewportSize), suppliers);
    QCOMPARE(server.requests, QList<QUrl>{kListUrl});
}

void MapSuppliersTest::_testListIsFetchedAgainAfterAFailure_data()
{
    QTest::addColumn<QByteArray>("body");

    QTest::newRow("no connection") << QByteArray();
    QTest::newRow("the page of a captive portal") << QByteArrayLiteral("<html>Sign in</html>");
}

void MapSuppliersTest::_testListIsFetchedAgainAfterAFailure()
{
    QFETCH(QByteArray, body);

    ManualScheduler scheduler;
    CannedNetworkAccessManager server;
    server.holdReplies = true;
    server.body = body;
    MapSuppliers mapSuppliers(&scheduler);
    mapSuppliers.setNetworkManager(&server);
    QSignalSpy fetchedSpy(&mapSuppliers, &MapSuppliers::listFetched);
    const auto ask = [&mapSuppliers] { return mapSuppliers.suppliersAt(kListUrl, QGeoCoordinate(0., 0.), 5., kViewportSize); };

    QVERIFY(ask().isEmpty());
    QCOMPARE(server.requestCount, 1);
    server.replies.constFirst()->finishNormally();

    // The map asks each time that it moves
    QVERIFY(ask().isEmpty());
    QCOMPARE(server.requestCount, 1);

    QVERIFY(scheduler.advanceBy(MapSuppliers::kRetryInterval));
    server.body = kList;
    QVERIFY(ask().isEmpty());
    QCOMPARE(server.requestCount, 2);
    server.replies.constLast()->finishNormally();
    QCOMPARE(fetchedSpy.count(), 1);
    QCOMPARE(ask(), QStringList{QStringLiteral("Globe")});
}

UT_REGISTER_TEST(MapSuppliersTest)
