#include "QGCCompassTest.h"

#include <array>
#include <chrono>

#include <QtSensors/QSensorBackend>
#include <QtSensors/QSensorManager>
#include <QtTest/QSignalSpy>

#include "QGCSensors.h"

using QGCSensors::QGCCompass;
using namespace std::chrono_literals;

namespace {

template <typename Reading>
class ScriptedBackend : public QSensorBackend
{
public:
    explicit ScriptedBackend(QSensor* sensor)
        : QSensorBackend(sensor)
    {
        setReading<Reading>(&reading);
    }

    void start() override {}

    void stop() override {}

    void report(std::chrono::microseconds elapsed = 100ms)
    {
        reading.setTimestamp(reading.timestamp() + elapsed.count());
        newReadingAvailable();
    }

    Reading reading;
};

/// Offers scripted sensors while it lives.
class ScriptedCompass : public QSensorBackendFactory
{
public:
    ScriptedCompass()
    {
        for (const char* const type : TYPES) {
            QSensorManager::registerBackend(type, IDENTIFIER, this);
        }
    }

    ~ScriptedCompass() override
    {
        for (const char* const type : TYPES) {
            QSensorManager::unregisterBackend(type, IDENTIFIER);
        }
    }

    QSensorBackend* createBackend(QSensor* sensor) override
    {
        if (sensor->type() == QMagnetometer::sensorType) {
            return magnetometer = new ScriptedBackend<QMagnetometerReading>(sensor);
        }
        if (sensor->type() == QAccelerometer::sensorType) {
            return accelerometer = new ScriptedBackend<QAccelerometerReading>(sensor);
        }
        return compass = new ScriptedBackend<QCompassReading>(sensor);
    }

    void report(qreal azimuth, qreal calibration = 1, std::chrono::microseconds elapsed = 100ms)
    {
        compass->reading.setAzimuth(azimuth);
        compass->reading.setCalibrationLevel(calibration);
        compass->report(elapsed);
    }

    static constexpr const char* IDENTIFIER = "qgc.scripted.compass";
    ScriptedBackend<QCompassReading>* compass = nullptr;
    ScriptedBackend<QMagnetometerReading>* magnetometer = nullptr;
    ScriptedBackend<QAccelerometerReading>* accelerometer = nullptr;

private:
    const std::array<const char*, 3> TYPES{QCompass::sensorType, QMagnetometer::sensorType, QAccelerometer::sensorType};
};

}  // namespace

void QGCCompassTest::_calibration()
{
    ScriptedCompass scripted;
    QGCCompass compass(nullptr, ScriptedCompass::IDENTIFIER);
    QSignalSpy changes(&compass, &QGCCompass::readingChanged);
    QVERIFY(compass.start());
    QVERIFY(scripted.compass);
    QVERIFY(qIsNaN(compass.heading()));
    // What Android reports for a level device whose magnetometer is at low accuracy.
    scripted.report(90, 4. / 6.);
    QVERIFY(qIsNaN(compass.heading()));
    QCOMPARE(changes.size(), 0);
    scripted.report(90);
    QCOMPARE(compass.heading(), 90);
    scripted.report(90.5);
    QCOMPARE(changes.size(), 1);
    scripted.report(90, 0);
    QVERIFY(qIsNaN(compass.heading()));
    QCOMPARE(changes.size(), 2);
    // Smoothing starts over rather than turning from the old direction.
    scripted.report(-90);
    QCOMPARE(compass.heading(), 270);
}

void QGCCompassTest::_smoothsAcrossNorth_data()
{
    QTest::addColumn<std::chrono::milliseconds>("interval");
    QTest::newRow("10-hz") << 100ms;
    QTest::newRow("100-hz") << 10ms;
}

void QGCCompassTest::_smoothsAcrossNorth()
{
    QFETCH(std::chrono::milliseconds, interval);
    ScriptedCompass scripted;
    QGCCompass compass(nullptr, ScriptedCompass::IDENTIFIER);
    QVERIFY(compass.start());
    scripted.report(350);
    const auto turnFor = [&](std::chrono::milliseconds duration) {
        for (auto elapsed = 0ms; elapsed < duration; elapsed += interval) {
            scripted.report(10, 1, interval);
        }
    };
    turnFor(100ms);
    QCOMPARE_GT(compass.heading(), 350);
    QCOMPARE_LT(compass.heading(), 356);
    turnFor(3s);
    QCOMPARE_GT(compass.heading(), 8.5);
    QCOMPARE_LT(compass.heading(), 10.1);
}

void QGCCompassTest::_field()
{
    ScriptedCompass scripted;
    QGCCompass compass(nullptr, ScriptedCompass::IDENTIFIER);
    QSignalSpy changes(&compass, &QGCCompass::readingChanged);
    QVERIFY(compass.start());
    scripted.report(90);
    QCOMPARE(changes.size(), 1);
    QVERIFY(qIsNaN(compass.field().horizontal));

    // The device stands on its bottom edge, so gravity is along its y axis.
    scripted.accelerometer->reading.setY(9.8);
    scripted.accelerometer->report();
    scripted.magnetometer->reading.setX(3e-5);
    scripted.magnetometer->reading.setY(-5e-5);
    scripted.magnetometer->reading.setZ(4e-5);
    scripted.magnetometer->report();
    scripted.report(90);
    QCOMPARE(changes.size(), 2);
    QCOMPARE_LT(qAbs(compass.field().horizontal - 50000), 1);
    QCOMPARE_LT(qAbs(compass.field().down - 50000), 1);

    // A changed field is reported even when the heading is not.
    scripted.magnetometer->reading.setY(-2e-5);
    scripted.magnetometer->report();
    scripted.report(90, 1, 5s);
    QCOMPARE(changes.size(), 3);
    QCOMPARE_LT(qAbs(compass.field().down - 20000), 10);
}

void QGCCompassTest::_screenRotation_data()
{
    QTest::addColumn<Qt::ScreenOrientation>("current");
    QTest::addColumn<qreal>("expected");
    QTest::newRow("natural") << Qt::PortraitOrientation << 300.;
    // The device's right edge is at the top.
    QTest::newRow("landscape") << Qt::LandscapeOrientation << 30.;
    QTest::newRow("upside-down") << Qt::InvertedPortraitOrientation << 120.;
    QTest::newRow("inverted-landscape") << Qt::InvertedLandscapeOrientation << 210.;
}

void QGCCompassTest::_screenRotation()
{
    QFETCH(Qt::ScreenOrientation, current);
    QFETCH(qreal, expected);
    QCOMPARE(QGCCompass::screenHeading(300, Qt::PortraitOrientation, current), expected);
}

UT_REGISTER_TEST(QGCCompassTest, TestLabel::Unit, TestLabel::Utilities)
