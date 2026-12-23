#pragma once

#include <complex>
#include <optional>

#include <QtSensors/QAccelerometer>
#include <QtSensors/QAmbientTemperatureSensor>
#include <QtSensors/QCompass>
#include <QtSensors/QMagnetometer>
#include <QtSensors/QPressureSensor>

#include "GeomagneticField.h"

namespace QGCSensors {

////////////////////////////////////////////////////////////////////

class QGCAmbientTemperatureFilter : public QAmbientTemperatureFilter
{
public:
    QGCAmbientTemperatureFilter();
    ~QGCAmbientTemperatureFilter();

    bool filter(QAmbientTemperatureReading* reading) final;

private:
    static constexpr const qreal s_minValidTemperatureC = -40.;
    static constexpr const qreal s_maxValidTemperatureC = 85.;
};

class QGCAmbientTemperature : public QObject
{
    Q_OBJECT

public:
    QGCAmbientTemperature(QObject* parent = nullptr);
    ~QGCAmbientTemperature();

    static QGCAmbientTemperature* instance();

    qreal temperature() const { return _temperatureC; }

    bool init();
    void quit();

signals:
    void temperatureUpdated(qreal temperature);

private:
    QAmbientTemperatureSensor* _ambientTemperature = nullptr;
    std::shared_ptr<QGCAmbientTemperatureFilter> _ambientTemperatureFilter = nullptr;

    QMetaObject::Connection _readingChangedConnection;

    qreal _temperatureC = 0;
};

////////////////////////////////////////////////////////////////////

class QGCPressureFilter : public QPressureFilter
{
public:
    QGCPressureFilter();
    ~QGCPressureFilter();

    bool filter(QPressureReading* reading) final;

private:
    static constexpr const qreal s_minValidPressurePa = 45000.;
    static constexpr const qreal s_maxValidPressurePa = 110000.;

    static constexpr const qreal s_minValidTemperatureC = -40.;
    static constexpr const qreal s_maxValidTemperatureC = 85.;
};

class QGCPressure : public QObject
{
    Q_OBJECT

public:
    QGCPressure(QObject* parent = nullptr);
    ~QGCPressure();

    static QGCPressure* instance();

    qreal pressure() const { return _pressurePa; }
    qreal temperature() const { return _temperatureC; }

    bool init();
    void quit();

signals:
    void pressureUpdated(qreal pressure, qreal temperature);

private:
    QPressureSensor* _pressure = nullptr;
    std::shared_ptr<QGCPressureFilter> _pressureFilter = nullptr;

    QMetaObject::Connection _readingChangedConnection;

    qreal _temperatureC = 0;
    qreal _pressurePa = 0;
};

////////////////////////////////////////////////////////////////////

/// The direction the top of the screen faces, from this device's magnetic compass.
/// Nothing uses it yet. It is meant for PositionManager::setCompassReading(), which rejects a disturbed magnetic field:
/// on a tablet that rated its compass as fully calibrated the heading was tens of degrees off. That check has not been
/// tried outdoors.
class QGCCompass : public QObject
{
    Q_OBJECT

public:
    /// @param identifier The Qt sensors to use, or empty for the default ones.
    explicit QGCCompass(QObject* parent = nullptr, const QByteArray& identifier = {});
    ~QGCCompass();

    static QGCCompass* instance();

    /// False when this device has no usable compass.
    bool start();

    /// Degrees clockwise from magnetic north, or NaN without a well-calibrated reading.
    qreal heading() const { return _heading; }

    /// The magnetic field the device measures; unknown while it has no magnetometer or accelerometer reading.
    const MagneticFieldStrength& field() const { return _field; }

    /// The heading of the top of the screen, given that of the device's natural top edge.
    static qreal screenHeading(qreal azimuth, Qt::ScreenOrientation natural, Qt::ScreenOrientation current);

signals:
    /// The heading or the field changed noticeably, or the heading became known or unknown.
    void readingChanged(qreal heading, const MagneticFieldStrength& field);

private:
    void _handleReading();
    MagneticFieldStrength _measuredField() const;
    void _setReading(qreal heading, const MagneticFieldStrength& field);

    /// Of the calibration levels Qt derives from the platform's accuracy.
#if defined(Q_OS_DARWIN)
    static constexpr qreal MINIMUM_CALIBRATION = 1. - 30. / 360.;  ///< Within 30 degrees.
#else
    static constexpr qreal MINIMUM_CALIBRATION = 0.8;  ///< On Android, the magnetometer is at least at medium accuracy.
#endif
    static constexpr qreal SMOOTHING_SECONDS = 0.5;
    static constexpr qreal MINIMUM_CHANGE_DEGREES = 1.;
    static constexpr qreal MINIMUM_CHANGE_NANOTESLA = 1000.;

    QCompass* const _compass;
    QMagnetometer* const _magnetometer;
    QAccelerometer* const _accelerometer;

    struct Smoothed
    {
        /// Averaging vectors handles the wrap at north.
        std::complex<qreal> direction;
        MagneticFieldStrength field;
        quint64 timestampUs = 0;
    };

    std::optional<Smoothed> _smoothed;
    qreal _heading = qQNaN();
    MagneticFieldStrength _field;
};

////////////////////////////////////////////////////////////////////

} /* namespace QGCSensors */
