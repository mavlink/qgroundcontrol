#include "GNSSPageTest.h"

#include <chrono>
#include <memory>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QSet>
#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

#include "GPSReceiver.h"
#include "GPSSolutionHistory.h"
#include "ManualScheduler.h"
#include "Receiver/Support/GPSReceiverTestSupport.h"
#include "Support/GPSQmlTestHelpers.h"

using namespace GPSTest;
using namespace std::chrono_literals;

namespace {

/// The page with its own two receivers, in a window.
struct GNSSPageFixture
{
    explicit GNSSPageFixture(bool startWithPositionReceiver = false, int windowHeight = 1000)
        : window(1200, windowHeight)
    {
        QVariantMap properties{{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())},
                               {QStringLiteral("mainReceiver"), QVariant::fromValue(&main.receiver)},
                               {QStringLiteral("positionReceiver"), QVariant::fromValue(&position.receiver)}};
        if (startWithPositionReceiver) {
            properties.insert(QStringLiteral("initialReceiver"), QVariant::fromValue(&position.receiver));
            properties.insert(QStringLiteral("showSatellites"), true);
        }
        page = engine.create(sourceQmlUrl(QStringLiteral("GPS/Qml/Analyze/GNSSPage.qml")), properties);
    }

    QQuickItem* root() const { return qobject_cast<QQuickItem*>(page.get()); }

    /// The value shown in the header of a chart.
    QString value(const char* chart) const
    {
        const auto charts = visibleItems(root(), chart);
        const auto values = charts.size() == 1 ? visibleItems(charts.first(), "gpsHistoryValue") : QList<QQuickItem*>();
        return values.size() == 1 ? values.first()->property("text").toString() : QString();
    }

    ManualScheduler scheduler;
    ScriptedGPSReceiver main{&scheduler};
    ScriptedGPSReceiver position{&scheduler, {.positionOnly = true}};
    QmlWindowFixture window;
    QmlEngine engine;
    std::unique_ptr<QObject> page;
};

GPSSolutionReading reading(GPSFixQuality fixType, double used)
{
    GPSSolutionReading result;
    result.fixType = fixType;
    result.satellitesUsed = used;
    return result;
}

}  // namespace

void GNSSPageTest::_chartsReceiverHistory()
{
    GNSSPageFixture fixture;
    QVERIFY2(fixture.root(), qPrintable(fixture.engine.lastError()));
    QVERIFY(fixture.window.show());
    QCOMPARE(visibleItems(fixture.root(), "gnssNoHistory").size(), 1);
    QVERIFY(visibleItems(fixture.root(), "gnssFixChart").isEmpty());

    GPSSolutionHistory* const history = fixture.main.receiver.solutionHistory();
    history->add(reading(GPSFixQuality::Fix3D, 7));
    QVERIFY(fixture.scheduler.advanceBy(60s));
    GPSSolutionReading latest = reading(GPSFixQuality::RTKFixed, 21);
    latest.correctionBytesPerSecond = 0;
    history->add(latest);
    QVERIFY(visibleItems(fixture.root(), "gnssNoHistory").isEmpty());

    // The page follows the history by itself.
    QTRY_COMPARE_WITH_TIMEOUT(fixture.value("gnssSatellitesChart"), QStringLiteral("21"), TestTimeout::mediumMs());
    QCOMPARE(fixture.value("gnssAccuracyChart"), QStringLiteral("–"));
    QVERIFY(fixture.value("gnssFixChart").contains(QStringLiteral("fixed")));
    const auto periods = visibleItems(fixture.root(), "gpsFixPeriod");
    QCOMPARE(periods.size(), 2);
    QVERIFY(periods.first()->height() < periods.last()->height());

    // The scale stays readable while no corrections arrive.
    QSet<QString> scale;
    for (const auto* label : visibleItems(visibleItems(fixture.root(), "gnssCorrectionsChart").first(), "gpsHistoryScale")) {
        scale.insert(label->property("text").toString());
    }
    QCOMPARE(scale.size(), 3);

    // Pointing at a time in one chart shows it in all of them.
    auto* const chart = visibleItems(fixture.root(), "gnssSatellitesChart").first();
    QVERIFY(QMetaObject::invokeMethod(chart, "cursorMoved", Q_ARG(double, 60.)));
    QCOMPARE(fixture.value("gnssSatellitesChart"), QStringLiteral("7"));
    QVERIFY(fixture.value("gnssFixChart").contains(QStringLiteral("3D Lock")));
    QVERIFY(QMetaObject::invokeMethod(chart, "cursorMoved", Q_ARG(double, -1.)));

    // A tap marks the time until it is tapped again.
    QVERIFY(fixture.window.waitForPolish());
    QPointingDevice* const touchScreen = QTest::createTouchDevice();
    const auto tapStart = [&fixture, chart, touchScreen]() {
        const QPoint point = chart->mapToScene(QPointF(1, chart->height() / 2)).toPoint();
        QTest::touchEvent(fixture.window.window(), touchScreen).press(0, point);
        QTest::touchEvent(fixture.window.window(), touchScreen).release(0, point);
    };
    tapStart();
    QTRY_VERIFY_WITH_TIMEOUT(chart->property("cursorAgo").toReal() > 60, TestTimeout::shortMs());
    tapStart();
    QTRY_COMPARE_WITH_TIMEOUT(chart->property("cursorAgo").toReal(), -1., TestTimeout::shortMs());

    QVERIFY(QMetaObject::invokeMethod(visibleItems(fixture.root(), "gnssClearHistory").first(), "click"));
    QCOMPARE(visibleItems(fixture.root(), "gnssNoHistory").size(), 1);
}

void GNSSPageTest::_choosesReceiverInUse()
{
    GNSSPageFixture fixture;
    QVERIFY2(fixture.root(), qPrintable(fixture.engine.lastError()));
    QVERIFY(fixture.window.show());
    QVERIFY(visibleItems(fixture.root(), "gnssReceiverPicker").isEmpty());

    fixture.position.receiver.solutionHistory()->add(reading(GPSFixQuality::Fix3D, 7));
    QTRY_COMPARE_WITH_TIMEOUT(fixture.value("gnssSatellitesChart"), QStringLiteral("7"), TestTimeout::mediumMs());
    auto* const picker = visibleItems(fixture.root(), "gnssReceiverPicker").value(0);
    QVERIFY(picker);
    QCOMPARE(picker->property("currentIndex").toInt(), 1);
    QVERIFY(QMetaObject::invokeMethod(picker, "activated", Q_ARG(int, 0)));
    QCOMPARE(visibleItems(fixture.root(), "gnssNoHistory").size(), 1);
}

void GNSSPageTest::_showsSatellitesOfReceiver()
{
    GNSSPageFixture fixture(true);
    QVERIFY2(fixture.root(), qPrintable(fixture.engine.lastError()));
    QVERIFY(fixture.window.show());
    QVERIFY(visibleItems(fixture.root(), "gnssSatellites").isEmpty());
    const auto connectWith = [](ScriptedGPSReceiver& scripted, const GPSReceiver::Configuration& configuration, uint16_t id) {
        QVERIFY(connectOverTcp(scripted.receiver, configuration));
        scripted.workers.current()->ready();
        scripted.workers.current()->satellites(
            {.inView = 1, .used = 1, .constellations = {{GPSConstellation::GPS, 1, 1}}, .satellites = {{GPSConstellation::GPS, id, 90, 45, true, 38, GPSSatellite::Use::Used}}});
    };
    const auto codes = [&fixture]() {
        QStringList result;
        for (const auto* bar : visibleItems(fixture.root(), "gpsSatelliteBar")) {
            result.append(bar->property("code").toString());
        }
        return result;
    };
    QVERIFY_NO_FAILURE(connectWith(fixture.main, receiverConfiguration(), 2));
    QVERIFY_NO_FAILURE(connectWith(fixture.position, receiverConfiguration(kPassiveManufacturer), 5));

    // The page opened for the position receiver, although both are in use.
    QCOMPARE(codes(), QStringList(QStringLiteral("G05")));
    auto* const picker = visibleItems(fixture.root(), "gnssReceiverPicker").value(0);
    QVERIFY(picker);
    QVERIFY(QMetaObject::invokeMethod(picker, "activated", Q_ARG(int, 0)));
    QCOMPARE(codes(), QStringList(QStringLiteral("G02")));
    fixture.main.receiver.disconnectReceiver();
    QVERIFY(visibleItems(fixture.root(), "gnssSatellites").isEmpty());
}

void GNSSPageTest::_opensAtSatellites()
{
    GNSSPageFixture fixture(true, 400);
    QVERIFY2(fixture.root(), qPrintable(fixture.engine.lastError()));
    QVERIFY(fixture.window.show());
    QVERIFY(connectOverTcp(fixture.position.receiver, receiverConfiguration(kPassiveManufacturer)));
    auto* const worker = fixture.position.workers.current();
    worker->ready();
    worker->satellites(
        {.inView = 1, .used = 1, .constellations = {{GPSConstellation::GPS, 1, 1}}, .satellites = {{GPSConstellation::GPS, 5, 90, 45, true, 38, GPSSatellite::Use::Used}}});
    // The charts above appear with the first solution and move the satellites down.
    fixture.position.receiver.solutionHistory()->add(reading(GPSFixQuality::Fix3D, 7));

    auto* const flickable = visibleItems(fixture.root(), "gnssPage").value(0);
    auto* const satellites = visibleItems(fixture.root(), "gnssSatellites").value(0);
    QVERIFY(flickable && satellites);
    QTRY_VERIFY_WITH_TIMEOUT(satellites->y() > flickable->height(), TestTimeout::mediumMs());
    QTRY_COMPARE_WITH_TIMEOUT(satellites->mapToItem(flickable, QPointF()).y(), 0., TestTimeout::mediumMs());

    // Once the user scrolls, new content leaves the page where it is.
    QVERIFY(QMetaObject::invokeMethod(flickable, "movementStarted"));
    QVERIFY(flickable->setProperty("contentY", 0));
    const qreal height = flickable->property("contentHeight").toReal();
    worker->satellites(
        {.inView = 2,
         .used = 1,
         .constellations = {{GPSConstellation::GPS, 1, 1}, {GPSConstellation::Galileo, 1, 0}},
         .satellites = {{GPSConstellation::GPS, 5, 90, 45, true, 38, GPSSatellite::Use::Used}, {GPSConstellation::Galileo, 7, 45, 45, true, 30, GPSSatellite::Use::Unused}}});
    fixture.position.receiver.solutionHistory()->clear();
    QTRY_VERIFY_WITH_TIMEOUT(flickable->property("contentHeight").toReal() != height, TestTimeout::mediumMs());
    QCOMPARE(flickable->property("contentY").toReal(), 0.);
}

void GNSSPageTest::_deletesRecordings()
{
    ManualScheduler scheduler;
    ScriptedGPSReceiver scripted(&scheduler);
    const QString older = writeTempFile(QStringLiteral("GNSS-20260101-000000-000.gnss"), "older");
    const QString newer = writeTempFile(QStringLiteral("GNSS-20260102-000000-000.gnss"), "newer");
    (void) writeTempFile(QStringLiteral("other.txt"), "other");

    QmlWindowFixture window;
    QmlEngine engine;
    MessageDialog dialog;
    const auto list = engine.create(
        sourceQmlUrl(QStringLiteral("GPS/Qml/Analyze/GPSRecordings.qml")),
        {{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())},
         {QStringLiteral("receiver"), QVariant::fromValue(&scripted.receiver)},
         {QStringLiteral("directory"), QFileInfo(older).absolutePath()}});
    auto* const root = qobject_cast<QQuickItem*>(list.get());
    QVERIFY2(root, qPrintable(engine.lastError()));
    const auto names = [root]() {
        QStringList result;
        for (const auto* item : visibleItems(root, "gpsRecordingFile")) {
            result.append(item->property("text").toString());
        }
        return result;
    };
    QCOMPARE(names(), QStringList({QFileInfo(newer).fileName(), QFileInfo(older).fileName()}));

    auto* const remove = visibleItems(root, "gpsDeleteRecording").first();
    QVERIFY(QMetaObject::invokeMethod(remove, "click"));
    QVERIFY(dialog.cancel());
    QVERIFY(QFile::exists(newer));
    QVERIFY(QMetaObject::invokeMethod(remove, "click"));
    QVERIFY(dialog.accept());
    QVERIFY(!QFile::exists(newer));
    QCOMPARE(names(), QStringList(QFileInfo(older).fileName()));
}

UT_REGISTER_TEST(GNSSPageTest)
