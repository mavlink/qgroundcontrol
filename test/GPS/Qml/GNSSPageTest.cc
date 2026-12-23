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
    GNSSPageFixture()
    {
        page = engine.create(sourceQmlUrl(QStringLiteral("GPS/Qml/Analyze/GNSSPage.qml")),
                             {{QStringLiteral("parent"), QVariant::fromValue(window.contentItem())},
                              {QStringLiteral("mainReceiver"), QVariant::fromValue(&main.receiver)},
                              {QStringLiteral("positionReceiver"), QVariant::fromValue(&position.receiver)}});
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
    QmlWindowFixture window{1200, 1000};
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
