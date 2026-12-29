#include "GPSSiteAveragingTest.h"

#include <cmath>
#include <functional>
#include <limits>

#include <QtTest/QSignalSpy>

#include "GPSReceiver.h"
#include "GPSReceiverReports.h"
#include "GPSSiteAveraging.h"
#include "ManualScheduler.h"
#include "Qml/Support/GPSPanelFixtures.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"
#include "Support/RTKTestSites.h"

using namespace GPSTest;
using namespace std::chrono_literals;

namespace {

using State = GPSSiteAveraging::State;
using Change = std::function<void(GPSNavigationValues&)>;

constexpr quint64 SECOND_US = 1'000'000;

GPSNavigationValues rtkFix(double latitude = 47, double longitude = 8, double height = 500)
{
    GPSNavigationValues navigation;
    navigation.fixType = GPSFixQuality::RTKFixed;
    navigation.latitudeDegrees = latitude;
    navigation.longitudeDegrees = longitude;
    navigation.altitudeEllipsoidMeters = height;
    navigation.horizontalAccuracyMeters = 0.03f;
    navigation.verticalAccuracyMeters = 0.04f;
    return navigation;
}

/// Reports @a fix once a second for the averaging time, starting at @a startUs.
void complete(GPSSiteAveraging& averaging, const GPSNavigationValues& fix, quint64 startUs = SECOND_US)
{
    averaging.addReport(fix, startUs);
    averaging.start();
    for (int second = 1; second <= GPSSiteAveraging::DEFAULT_DURATION_SECONDS + 1; ++second) {
        averaging.addReport(fix, startUs + second * SECOND_US);
    }
}

}  // namespace

void GPSSiteAveragingTest::_needsMeasuredFix_data()
{
    QTest::addColumn<Change>("change");
    QTest::addColumn<bool>("available");
    QTest::newRow("rtk-fixed") << Change([](GPSNavigationValues&) {}) << true;
    QTest::newRow("rtk-float") << Change([](GPSNavigationValues& fix) { fix.fixType = GPSFixQuality::RTKFloat; }) << false;
    QTest::newRow("held-by-base") << Change([](GPSNavigationValues& fix) { fix.fixType = GPSFixQuality::Static; }) << false;
    QTest::newRow("no-position") << Change([](GPSNavigationValues& fix) { fix.latitudeDegrees = qQNaN(); }) << false;
    QTest::newRow("no-height") << Change([](GPSNavigationValues& fix) { fix.altitudeEllipsoidMeters = qQNaN(); }) << false;
    QTest::newRow("no-horizontal-accuracy") << Change([](GPSNavigationValues& fix) { fix.horizontalAccuracyMeters = std::numeric_limits<float>::quiet_NaN(); }) << false;
    QTest::newRow("no-vertical-accuracy") << Change([](GPSNavigationValues& fix) { fix.verticalAccuracyMeters = 0; }) << false;
}

void GPSSiteAveragingTest::_needsMeasuredFix()
{
    QFETCH(Change, change);
    QFETCH(bool, available);
    GPSSiteAveraging averaging;
    averaging.start();
    QCOMPARE(averaging.state(), State::Idle);
    auto fix = rtkFix();
    change(fix);
    averaging.addReport(fix, SECOND_US);
    QCOMPARE(averaging.available(), available);
    averaging.start();
    QCOMPARE(averaging.state(), available ? State::Averaging : State::Idle);
}

void GPSSiteAveragingTest::_averages_data()
{
    QTest::addColumn<double>("longitude");
    QTest::addColumn<int>("seconds");
    QTest::newRow("east") << 8.0 << GPSSiteAveraging::DEFAULT_DURATION_SECONDS;
    QTest::newRow("antimeridian") << 180.0 << GPSSiteAveraging::DEFAULT_DURATION_SECONDS;
    QTest::newRow("longer") << 8.0 << 300;
}

void GPSSiteAveragingTest::_averages()
{
    QFETCH(double, longitude);
    QFETCH(int, seconds);
    constexpr double OFFSET = 5e-7;
    const auto sample = [longitude](int second) {
        const double side = second % 2 ? 1 : -1;
        return rtkFix(47 + side * OFFSET, std::remainder(longitude + side * OFFSET, 360.), 500 + side * 0.02);
    };
    GPSSiteAveraging averaging;
    averaging.addReport(sample(0), SECOND_US);
    averaging.start(seconds);
    QCOMPARE(averaging.durationSeconds(), seconds);
    // Pairs of opposite samples cancel out, and a repeated report counts once.
    for (int second = 1; second <= seconds; ++second) {
        averaging.addReport(sample(second), second * SECOND_US);
        averaging.addReport(sample(second), second * SECOND_US);
        QCOMPARE(averaging.state(), State::Averaging);
        QCOMPARE(averaging.elapsedSeconds(), second - 1);
        QVERIFY(!averaging.position().isValid());
    }
    // One report more than the pairs: the average leans toward it by its share.
    averaging.addReport(sample(seconds + 1), (seconds + 1) * SECOND_US);
    QCOMPARE(averaging.state(), State::Complete);
    QCOMPARE(averaging.elapsedSeconds(), seconds);
    const double share = 1. / (seconds + 1);
    const QGeoCoordinate position = averaging.position();
    QVERIFY(qAbs(position.latitude() - (47 + share * OFFSET)) < 1e-11);
    QVERIFY(qAbs(std::remainder(position.longitude() - longitude - share * OFFSET, 360.)) < 1e-11);
    QVERIFY(qAbs(position.altitude() - (500 + share * 0.02)) < 1e-6);
    QVERIFY(qAbs(averaging.accuracy() - 0.05) < 1e-6);
}

void GPSSiteAveragingTest::_stops_data()
{
    QTest::addColumn<std::function<void(GPSSiteAveraging&)>>("event");
    QTest::addColumn<bool>("available");
    QTest::addColumn<QString>("problem");
    using Event = std::function<void(GPSSiteAveraging&)>;
    const auto report = [](const GPSNavigationValues& fix) { return Event([fix](GPSSiteAveraging& averaging) { averaging.addReport(fix, 3 * SECOND_US); }); };
    auto lost = rtkFix();
    lost.fixType = GPSFixQuality::RTKFloat;
    QTest::newRow("fix-lost") << report(lost) << false << QStringLiteral("RTK fix was lost");
    QTest::newRow("moved") << report(rtkFix(47.00001)) << true << QStringLiteral("moved");
    QTest::newRow("raised") << report(rtkFix(47, 8, 500.3)) << true << QStringLiteral("moved");
    QTest::newRow("silent") << Event([](GPSSiteAveraging& averaging) { averaging.interrupt(); }) << false << QStringLiteral("stopped reporting");
    QTest::newRow("cancelled") << Event([](GPSSiteAveraging& averaging) { averaging.cancel(); }) << true << QString();
    QTest::newRow("disconnected") << Event([](GPSSiteAveraging& averaging) { averaging.reset(); }) << false << QString();
}

void GPSSiteAveragingTest::_stops()
{
    QFETCH(std::function<void(GPSSiteAveraging&)>, event);
    QFETCH(bool, available);
    QFETCH(QString, problem);
    GPSSiteAveraging averaging;
    averaging.addReport(rtkFix(), SECOND_US);
    averaging.start();
    averaging.addReport(rtkFix(), 2 * SECOND_US);
    QSignalSpy changes(&averaging, &GPSSiteAveraging::changed);
    event(averaging);
    QCOMPARE(changes.size(), 1);
    QCOMPARE(averaging.state(), State::Idle);
    QCOMPARE(averaging.available(), available);
    QCOMPARE(averaging.problem().isEmpty(), problem.isEmpty());
    QVERIFY(averaging.problem().contains(problem));
    // Starting again takes the full time and clears the problem.
    complete(averaging, rtkFix(48), 10 * SECOND_US);
    QCOMPARE(averaging.state(), State::Complete);
    QCOMPARE(averaging.position().latitude(), 48);
    QVERIFY(averaging.problem().isEmpty());
}

void GPSSiteAveragingTest::_savesSite()
{
    RTKSettingsFixture settings(gpsReceiverManufacturerForType(GPSType::ublox));
    RTKSettings* const rtk = settings.settings;
    const QString name = QStringLiteral("North field");
    GPSSiteAveraging averaging;
    QVERIFY(!averaging.save(name));
    complete(averaging, rtkFix());
    QVERIFY(!averaging.save(QStringLiteral(" ")));
    QVERIFY(!averaging.problem().isEmpty());
    QVERIFY(averaging.savedSite().isEmpty());

    // The receiver can stop or lose its fix before the user has named the site.
    averaging.interrupt();
    averaging.addReport({}, 100 * SECOND_US);
    QVERIFY(averaging.save(QStringLiteral(" North field ")));
    QCOMPARE(averaging.savedSite(), name);
    QVERIFY(averaging.problem().isEmpty());
    QCOMPARE(rtk->baseSites().size(), 1);
    const RTKBaseSite site = rtk->baseSites().first();
    QCOMPARE(site.name, name);
    QCOMPARE(site.latitude, 47);
    QCOMPARE(site.longitude, 8);
    QCOMPARE(site.altitude, 500);
    QVERIFY(qAbs(site.accuracy - 0.05) < 1e-6);
    QCOMPARE(site.antennaHeight, 0);
    // A running base keeps its position until the user chooses the site.
    QCOMPARE(rtk->fixedBasePositionLatitude()->rawValue().toDouble(), 0);
}

void GPSSiteAveragingTest::_followsReceiver()
{
    ManualScheduler scheduler;
    ScriptedGPSReceiver harness(&scheduler);
    GPSReceiver& receiver = harness.receiver;
    GPSSiteAveraging& averaging = *receiver.siteAveraging();
    QVERIFY(connectOverTcp(receiver, receiverConfiguration(kPassiveManufacturer)));
    harness.workers.current()->ready();
    const auto report = [&] {
        GPSPositionReport fix;
        fix.navigation = rtkFix();
        harness.workers.current()->position(fix);
    };
    report();
    QVERIFY(averaging.available());
    averaging.start();
    report();
    QCOMPARE(averaging.state(), State::Averaging);
    QVERIFY(scheduler.advanceBy(GPSPositionReport::FRESHNESS_TIMEOUT));
    QCOMPARE(averaging.state(), State::Idle);
    QVERIFY(averaging.problem().contains(QStringLiteral("stopped reporting")));

    report();
    averaging.start();
    for (int second = 0; second <= GPSSiteAveraging::DEFAULT_DURATION_SECONDS; ++second) {
        report();
        QVERIFY(scheduler.advanceBy(1s));
    }
    QCOMPARE(averaging.state(), State::Complete);
    // Another receiver's position must not be saved as this one's.
    receiver.disconnectReceiver();
    QCOMPARE(averaging.state(), State::Idle);
    QVERIFY(!averaging.position().isValid());
}

UT_REGISTER_TEST(GPSSiteAveragingTest)
