#include "QGCSensors.h"

#include <cmath>
#include <initializer_list>

#include <QtCore/QApplicationStatic>
#include <QtCore/QtMath>
#include <QtGui/QGuiApplication>
#include <QtGui/QScreen>
#include <QtGui/QVector3D>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(QGCSensorsLog, "Utilities.QGCSensors")

namespace QGCSensors {

////////////////////////////////////////////////////////////////////

Q_APPLICATION_STATIC(QGCAmbientTemperature, s_ambientTemperature);

QGCAmbientTemperature* QGCAmbientTemperature::instance()
{
    return s_ambientTemperature();
}

QGCAmbientTemperature::QGCAmbientTemperature(QObject* parent)
    : QObject(parent)
    , _ambientTemperature(new QAmbientTemperatureSensor(this))
    , _ambientTemperatureFilter(std::make_shared<QGCAmbientTemperatureFilter>())
{
    connect(
        _ambientTemperature, &QAmbientTemperatureSensor::sensorError, this, [](int error) { qCWarning(QGCSensorsLog) << Q_FUNC_INFO << "QAmbientTemperature error:" << error; });

    if (!init()) {
        qCWarning(QGCSensorsLog) << Q_FUNC_INFO << "Error Initializing Ambient Temperature Sensor";
    }

    qCDebug(QGCSensorsLog) << Q_FUNC_INFO << this;
}

QGCAmbientTemperature::~QGCAmbientTemperature()
{
    qCDebug(QGCSensorsLog) << Q_FUNC_INFO << this;
}

bool QGCAmbientTemperature::init()
{
    _ambientTemperature->addFilter(_ambientTemperatureFilter.get());

    const bool connected = _ambientTemperature->connectToBackend();
    if (!connected) {
        qCWarning(QGCSensorsLog) << Q_FUNC_INFO << "Failed to connect to ambient temperature backend";
        return false;
    } else {
        qCDebug(QGCSensorsLog) << Q_FUNC_INFO << "Connected to ambient temperature backend:" << _ambientTemperature->identifier();
    }

    if (_ambientTemperature->isFeatureSupported(QSensor::SkipDuplicates)) {
        _ambientTemperature->setSkipDuplicates(true);
    }

    const qrangelist dataRates = _ambientTemperature->availableDataRates();
    if (!dataRates.isEmpty()) {
        qCDebug(QGCSensorsLog) << Q_FUNC_INFO << "Available Data Rates:" << dataRates;
        // _ambientTemperature->setDataRate(dataRates.first().first);
        qCDebug(QGCSensorsLog) << Q_FUNC_INFO << "Selected Data Rate:" << _ambientTemperature->dataRate();
    }

    const qoutputrangelist outputRanges = _ambientTemperature->outputRanges();
    if (!outputRanges.isEmpty()) {
        // qCDebug(QGCSensorsLog) << Q_FUNC_INFO << "Output Ranges:" << outputRanges;
        // _ambientTemperature->setOutputRange(outputRanges.first().first);
        const int outputRangeIndex = _ambientTemperature->outputRange();
        if (outputRangeIndex < outputRanges.size()) {
            const qoutputrange outputRange = outputRanges.at(_ambientTemperature->outputRange());
            qCDebug(QGCSensorsLog) << Q_FUNC_INFO << "Selected Output Range:" << outputRange.minimum << outputRange.maximum << outputRange.accuracy;
        }
    }

    _readingChangedConnection = connect(_ambientTemperature, &QAmbientTemperatureSensor::readingChanged, this, [this]() {
        QAmbientTemperatureReading* reading = _ambientTemperature->reading();
        if (!reading) {
            return;
        }

        _temperatureC = reading->temperature();

        emit temperatureUpdated(_temperatureC);
    });

    // _ambientTemperature->setActive(true);
    const bool started = _ambientTemperature->start();
    if (!started) {
        qCWarning(QGCSensorsLog) << Q_FUNC_INFO << "Failed to start ambient temperature";
        return false;
    }

    return true;
}

void QGCAmbientTemperature::quit()
{
    // _ambientTemperature->setActive(false);
    _ambientTemperature->stop();
    _ambientTemperature->disconnect(_readingChangedConnection);
}

QGCAmbientTemperatureFilter::QGCAmbientTemperatureFilter()
    : QAmbientTemperatureFilter()
{
    qCDebug(QGCSensorsLog) << Q_FUNC_INFO << this;
}

QGCAmbientTemperatureFilter::~QGCAmbientTemperatureFilter()
{
    qCDebug(QGCSensorsLog) << Q_FUNC_INFO << this;
}

bool QGCAmbientTemperatureFilter::filter(QAmbientTemperatureReading* reading)
{
    if (!reading) {
        return false;
    }

    const qreal temperature = reading->temperature();
    return ((temperature >= s_minValidTemperatureC) && (temperature <= s_maxValidTemperatureC));
}

////////////////////////////////////////////////////////////////////

Q_APPLICATION_STATIC(QGCPressure, s_pressure);

QGCPressure* QGCPressure::instance()
{
    return s_pressure();
}

QGCPressure::QGCPressure(QObject* parent)
    : QObject(parent)
    , _pressure(new QPressureSensor(this))
    , _pressureFilter(std::make_shared<QGCPressureFilter>())
{
    connect(_pressure, &QPressureSensor::sensorError, this, [](int error) { qCWarning(QGCSensorsLog) << Q_FUNC_INFO << "QPressure error:" << error; });

    if (!init()) {
        qCWarning(QGCSensorsLog) << Q_FUNC_INFO << "Error Initializing Pressure Sensor";
    }

    qCDebug(QGCSensorsLog) << Q_FUNC_INFO << this;
}

QGCPressure::~QGCPressure()
{
    qCDebug(QGCSensorsLog) << Q_FUNC_INFO << this;
}

bool QGCPressure::init()
{
    _pressure->addFilter(_pressureFilter.get());

    const bool connected = _pressure->connectToBackend();
    if (!connected) {
        qCWarning(QGCSensorsLog) << Q_FUNC_INFO << "Failed to connect to pressure backend";
        return false;
    } else {
        qCDebug(QGCSensorsLog) << Q_FUNC_INFO << "Connected to pressure backend:" << _pressure->identifier();
    }

    if (_pressure->isFeatureSupported(QSensor::SkipDuplicates)) {
        _pressure->setSkipDuplicates(true);
    }

    const qrangelist dataRates = _pressure->availableDataRates();
    if (!dataRates.isEmpty()) {
        qCDebug(QGCSensorsLog) << Q_FUNC_INFO << "Available Data Rates:" << dataRates;
        // _pressure->setDataRate(dataRates.first().first);
        qCDebug(QGCSensorsLog) << Q_FUNC_INFO << "Selected Data Rate:" << _pressure->dataRate();
    }

    const qoutputrangelist outputRanges = _pressure->outputRanges();
    if (!outputRanges.isEmpty()) {
        // qCDebug(QGCSensorsLog) << Q_FUNC_INFO << "Output Ranges:" << outputRanges;
        // _pressure->setOutputRange(outputRanges.first().first);
        const int outputRangeIndex = _pressure->outputRange();
        if (outputRangeIndex < outputRanges.size()) {
            const qoutputrange outputRange = outputRanges.at(_pressure->outputRange());
            qCDebug(QGCSensorsLog) << Q_FUNC_INFO << "Selected Output Range:" << outputRange.minimum << outputRange.maximum << outputRange.accuracy;
        }
    }

    _readingChangedConnection = connect(_pressure, &QPressureSensor::readingChanged, this, [this]() {
        QPressureReading* reading = _pressure->reading();
        if (!reading) {
            return;
        }

        _temperatureC = reading->temperature();
        _pressurePa = reading->pressure();
        emit pressureUpdated(_pressurePa, _temperatureC);
    });

    // _pressure->setActive(true);
    const bool started = _pressure->start();
    if (!started) {
        qCWarning(QGCSensorsLog) << Q_FUNC_INFO << "Failed to start pressure";
        return false;
    }

    return true;
}

void QGCPressure::quit()
{
    // _pressure->setActive(false);
    _pressure->stop();
    _pressure->disconnect(_readingChangedConnection);
}

QGCPressureFilter::QGCPressureFilter()
    : QPressureFilter()
{
    qCDebug(QGCSensorsLog) << Q_FUNC_INFO << this;
}

QGCPressureFilter::~QGCPressureFilter()
{
    qCDebug(QGCSensorsLog) << Q_FUNC_INFO << this;
}

bool QGCPressureFilter::filter(QPressureReading* reading)
{
    if (!reading) {
        return false;
    }

    const qreal temperature = reading->temperature();
    if ((temperature < s_minValidTemperatureC) || (temperature > s_maxValidTemperatureC)) {
        return false;
    }

    const qreal pressure = reading->pressure();
    if ((pressure < s_minValidPressurePa) || (pressure > s_maxValidPressurePa)) {
        return false;
    }

    return true;
}

////////////////////////////////////////////////////////////////////

Q_APPLICATION_STATIC(QGCCompass, s_compass);

QGCCompass* QGCCompass::instance()
{
    return s_compass();
}

QGCCompass::QGCCompass(QObject* parent, const QByteArray& identifier)
    : QObject(parent)
    , _compass(new QCompass(this))
    , _magnetometer(new QMagnetometer(this))
    , _accelerometer(new QAccelerometer(this))
{
    qCDebug(QGCSensorsLog) << this;
    for (QSensor* const sensor : std::initializer_list<QSensor*>{_compass, _magnetometer, _accelerometer}) {
        sensor->setIdentifier(identifier);
    }
    // With the platform's calibration, like the compass.
    _magnetometer->setReturnGeoValues(true);
    (void) connect(_compass, &QCompass::readingChanged, this, &QGCCompass::_handleReading);
    (void) connect(_compass, &QCompass::sensorError, this, [this](int error) {
        qCWarning(QGCSensorsLog) << "Compass error:" << error;
        _setReading(qQNaN(), {});
    });
}

QGCCompass::~QGCCompass()
{
    qCDebug(QGCSensorsLog) << this;
}

bool QGCCompass::start()
{
    if (!_compass->connectToBackend()) {
        qCDebug(QGCSensorsLog) << "This device has no compass";
        return false;
    }
    qCDebug(QGCSensorsLog) << "Starting compass" << _compass->identifier();
    // Without these the field stays unknown.
    (void) _magnetometer->start();
    (void) _accelerometer->start();
    return _compass->start();
}

qreal QGCCompass::screenHeading(qreal azimuth, Qt::ScreenOrientation natural, Qt::ScreenOrientation current)
{
    const auto* const screen = QGuiApplication::primaryScreen();
    const qreal heading = azimuth + (screen ? screen->angleBetween(current, natural) : 0);
    return std::fmod(heading + 360., 360.);
}

void QGCCompass::_handleReading()
{
    const QCompassReading* const reading = _compass->reading();
    const auto* const screen = QGuiApplication::primaryScreen();
    if (!reading || !screen) {
        return;
    }
    qCDebug(QGCSensorsLog) << "Compass azimuth" << reading->azimuth() << "calibration" << reading->calibrationLevel() << "screen" << screen->orientation();
    if (!qIsFinite(reading->azimuth()) || reading->calibrationLevel() < MINIMUM_CALIBRATION) {
        _setReading(qQNaN(), {});
        return;
    }
    const qreal measured = screenHeading(reading->azimuth(), screen->nativeOrientation(), screen->orientation());
    const auto direction = std::polar(1., qDegreesToRadians(measured));
    const MagneticFieldStrength field = _measuredField();
    if (_smoothed && qIsFinite(_smoothed->field.horizontal) == qIsFinite(field.horizontal)) {
        // Devices report from 10 to over 100 times a second.
        const qreal elapsedSeconds = qMax(0., (qreal(reading->timestamp()) - qreal(_smoothed->timestampUs)) / 1e6);
        const qreal weight = 1. - std::exp(-elapsedSeconds / SMOOTHING_SECONDS);
        _smoothed->direction += weight * (direction - _smoothed->direction);
        _smoothed->field.horizontal += weight * (field.horizontal - _smoothed->field.horizontal);
        _smoothed->field.down += weight * (field.down - _smoothed->field.down);
    } else {
        _smoothed = {.direction = direction, .field = field};
    }
    _smoothed->timestampUs = reading->timestamp();

    const qreal heading = std::fmod(qRadiansToDegrees(std::arg(_smoothed->direction)) + 360., 360.);
    const MagneticFieldStrength& smoothed = _smoothed->field;
    if (qIsNaN(_heading) || std::abs(std::remainder(heading - _heading, 360.)) >= MINIMUM_CHANGE_DEGREES || qIsFinite(_field.horizontal) != qIsFinite(smoothed.horizontal) ||
        std::hypot(smoothed.horizontal - _field.horizontal, smoothed.down - _field.down) >= MINIMUM_CHANGE_NANOTESLA) {
        _setReading(heading, smoothed);
    }
}

MagneticFieldStrength QGCCompass::_measuredField() const
{
    const QMagnetometerReading* const magnetic = _magnetometer->reading();
    const QAccelerometerReading* const acceleration = _accelerometer->reading();
    if (!magnetic || !acceleration || magnetic->timestamp() == 0 || acceleration->timestamp() == 0) {
        return {};
    }
    const auto vector = [](const auto& reading) { return QVector3D(static_cast<float>(reading.x()), static_cast<float>(reading.y()), static_cast<float>(reading.z())); };
    const QVector3D field = vector(*magnetic);
    // A resting accelerometer measures the force that holds it up.
    const QVector3D up = vector(*acceleration).normalized();
    if (up.isNull()) {
        return {};
    }
    constexpr double NANOTESLA_PER_TESLA = 1e9;
    const float upward = QVector3D::dotProduct(field, up);
    return {.horizontal = (field - upward * up).length() * NANOTESLA_PER_TESLA, .down = -upward * NANOTESLA_PER_TESLA};
}

void QGCCompass::_setReading(qreal heading, const MagneticFieldStrength& field)
{
    if (qIsNaN(heading)) {
        _smoothed.reset();
        if (qIsNaN(_heading)) {
            return;
        }
    }
    _heading = heading;
    _field = field;
    emit readingChanged(heading, field);
}

////////////////////////////////////////////////////////////////////

}  // namespace QGCSensors
