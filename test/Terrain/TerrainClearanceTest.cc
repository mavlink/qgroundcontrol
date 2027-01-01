#include "TerrainClearanceTest.h"

#include "TerrainClearance.h"

using TerrainClearance::Leg;
using TerrainClearance::Level;
using TerrainClearance::Sample;

namespace {

constexpr double kMinimum = 20;

/// A leg over ground at 0 m, whose clearances are at even distances along it
Leg makeClearanceLeg(double begin, double length, const QList<double>& clearances)
{
    Leg leg{.begin = begin, .length = length};
    for (qsizetype i = 0; i < clearances.count(); i++) {
        leg.samples.append({.distance = length * i / (clearances.count() - 1), .flightAlt = clearances[i], .terrainAlt = 0});
    }
    return leg;
}

Leg makeTakeoffLeg(double length, const QList<double>& clearances)
{
    Leg leg = makeClearanceLeg(0, length, clearances);
    leg.checkMinimum = false;
    leg.hitIgnoreBegin = 10;
    return leg;
}

Leg makeLandLeg(double length, const QList<double>& clearances)
{
    Leg leg = makeClearanceLeg(0, length, clearances);
    leg.checkMinimum = false;
    leg.hitIgnoreEnd = 10;
    return leg;
}

/// "low 25-75, hit 75-100", in whole meters
template <typename T>
QString describe(const QList<T>& ranges)
{
    QStringList parts;
    for (const T& range : ranges) {
        parts.append(QStringLiteral("%1 %2-%3").arg(range.level == Level::Hit ? QStringLiteral("hit") : QStringLiteral("low")).arg(qRound(range.begin)).arg(qRound(range.end)));
    }
    return parts.join(QStringLiteral(", "));
}

}  // namespace

void TerrainClearanceTest::_stretchesAndPlaces_data()
{
    QTest::addColumn<QList<Leg>>("legs");
    QTest::addColumn<QString>("stretches");
    QTest::addColumn<QString>("places");

    const auto row = [](const char* name, const QList<Leg>& legs, const QString& stretches, const QString& places) { QTest::newRow(name) << legs << stretches << places; };

    row("clear all along", {makeClearanceLeg(0, 100, {50, 40, 50})}, "", "");
    row("exactly at the minimum", {makeClearanceLeg(0, 100, {20, 20})}, "", "");
    // Both waypoints are high enough: 50 m down to 10 m, and up again
    row("ridge between two waypoints", {makeClearanceLeg(0, 200, {50, 10, 50})}, "low 75-125", "low 75-125");
    row("ridge above the path", {makeClearanceLeg(0, 200, {40, -40, 40})}, "low 25-50, hit 50-150, low 150-175", "hit 25-175");
    row("touching the ground", {makeClearanceLeg(0, 100, {0, 0})}, "hit 0-100", "hit 0-100");
    row("low over a waypoint", {makeClearanceLeg(0, 100, {30, 10}), makeClearanceLeg(100, 100, {10, 30})}, "low 50-150", "low 50-150");
    row("low twice", {makeClearanceLeg(0, 400, {30, 10, 30, 10, 30})}, "low 50-150, low 250-350", "low 50-150, low 250-350");
    row("straight down to below the minimum", {makeClearanceLeg(100, 0, {50, 5})}, "low 100-100", "low 100-100");

    row("takeoff from the ground", {makeTakeoffLeg(100, {0, 50})}, "", "");
    row("takeoff through a hill", {makeTakeoffLeg(100, {0, -10, 50})}, "hit 10-58", "hit 10-58");
    row("landing on the ground", {makeLandLeg(100, {50, 0})}, "", "");
    row("landing through a hill", {makeLandLeg(100, {50, -10, 0})}, "hit 42-90", "hit 42-90");

    Leg followsTerrain = makeClearanceLeg(0, 100, {10, 0});
    followsTerrain.checkHits = false;
    row("following the terrain", {followsTerrain}, "low 0-100", "low 0-100");

    Leg returnToHome = makeClearanceLeg(0, 100, {50, -50});
    returnToHome.checkMinimum = false;
    returnToHome.checkHits = false;
    row("not checked at all", {returnToHome}, "", "");
}

void TerrainClearanceTest::_stretchesAndPlaces()
{
    QFETCH(QList<Leg>, legs);
    QFETCH(QString, stretches);
    QFETCH(QString, places);

    const TerrainClearance::Result result = TerrainClearance::evaluate(legs, kMinimum);
    QCOMPARE(describe(result.stretches), stretches);
    QCOMPARE(describe(result.places), places);
    QVERIFY(result.missing.isEmpty());
}

void TerrainClearanceTest::_lowestClearance_data()
{
    QTest::addColumn<QList<Leg>>("legs");
    QTest::addColumn<double>("lowest");
    QTest::addColumn<double>("lowestDistance");
    QTest::addColumn<double>("lowestOfFirstPlace");

    QTest::newRow("clear mission") << QList<Leg>{makeClearanceLeg(0, 100, {50, 40}), makeClearanceLeg(100, 100, {40, 30})} << 30. << 200. << qQNaN();
    QTest::newRow("low place") << QList<Leg>{makeClearanceLeg(0, 200, {50, 10, 50})} << 10. << 100. << 10.;
    QTest::newRow("place over two legs") << QList<Leg>{makeClearanceLeg(0, 100, {15, 5}), makeClearanceLeg(100, 100, {5, -5})} << -5. << 200. << -5.;
    // These always go down to the ground
    QTest::newRow("takeoff and landing don't count") << QList<Leg>{makeTakeoffLeg(100, {0, 50}), makeClearanceLeg(100, 100, {50, 45}), makeLandLeg(100, {45, 0})} << 45. << 200.
                                                     << qQNaN();
}

void TerrainClearanceTest::_lowestClearance()
{
    QFETCH(QList<Leg>, legs);
    QFETCH(double, lowest);
    QFETCH(double, lowestDistance);
    QFETCH(double, lowestOfFirstPlace);

    const TerrainClearance::Result result = TerrainClearance::evaluate(legs, kMinimum);
    QCOMPARE(result.lowest, lowest);
    QCOMPARE(result.lowestDistance, lowestDistance);
    QCOMPARE(result.places.isEmpty() ? qQNaN() : result.places.first().lowest, lowestOfFirstPlace);
}

void TerrainClearanceTest::_missingTerrainIsNeitherLowNorClear()
{
    // Low up to 100 m. No terrain from there to 250 m: the last half of a leg, and a leg without any samples.
    Leg partly = makeClearanceLeg(0, 200, {10, 10, 10});
    partly.samples.last().terrainAlt = qQNaN();
    const Leg none{.begin = 200, .length = 50};
    const Leg known = makeClearanceLeg(250, 100, {40, 40});

    const TerrainClearance::Result result = TerrainClearance::evaluate({partly, none, known}, kMinimum);
    QCOMPARE(describe(result.stretches), QStringLiteral("low 0-100"));
    QCOMPARE(result.missing.count(), 1);
    QCOMPARE(result.missing.first().begin, 100.);
    QCOMPARE(result.missing.first().end, 250.);
    QCOMPARE(result.missingDistance(), 150.);
}

void TerrainClearanceTest::_scaleTop_data()
{
    QTest::addColumn<double>("minimum");
    QTest::addColumn<double>("lowest");
    QTest::addColumn<double>("highest");
    QTest::addColumn<double>("top");

    QTest::newRow("high stretch is cut off at four times the minimum") << kMinimum << 10. << 500. << 80.;
    QTest::newRow("lowest clearance stays in view") << kMinimum << 200. << 500. << 250.;
    QTest::newRow("no empty room above a low mission") << kMinimum << 10. << 40. << 50.;
    QTest::newRow("minimum stays in view") << kMinimum << 5. << 10. << 25.;
    QTest::newRow("nothing known") << kMinimum << qQNaN() << qQNaN() << 25.;
    QTest::newRow("hit without a minimum") << 0. << -120. << 300. << 80.;
}

void TerrainClearanceTest::_scaleTop()
{
    QFETCH(double, minimum);
    QFETCH(double, lowest);
    QFETCH(double, highest);
    QFETCH(double, top);

    QCOMPARE(TerrainClearance::scaleTop(minimum, lowest, highest), top);
}

UT_REGISTER_TEST(TerrainClearanceTest)
