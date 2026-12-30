#include "VehicleClockFactGroup.h"

#include <limits>

#include <QtCore/QDateTime>
#include <QtCore/QLocale>
#include <QtCore/QTime>

#include "QGCFormat.h"

VehicleClockFactGroup::VehicleClockFactGroup(QObject* parent)
    : FactGroup(1000, QStringLiteral(":/json/Vehicle/ClockFact.json"), parent)
{
    _addFact(&_currentTimeFact);
    _addFact(&_currentUTCTimeFact);
    _addFact(&_currentDateFact);

    _currentTimeFact.setRawValue(QTime().toString());
    _currentUTCTimeFact.setRawValue(std::numeric_limits<float>::quiet_NaN());
    _currentDateFact.setRawValue(std::numeric_limits<float>::quiet_NaN());
}

void VehicleClockFactGroup::_updateAllValues()
{
    currentTime()->setRawValue(QTime::currentTime().toString());
    currentUTCTime()->setRawValue(QDateTime::currentDateTimeUtc().time().toString());
    currentDate()->setRawValue(QDateTime::currentDateTime().toString(QGC::applicationLocale().dateFormat(QLocale::ShortFormat)));

    _setTelemetryAvailable(true);

    FactGroup::_updateAllValues();
}
