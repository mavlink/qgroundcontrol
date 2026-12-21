#include "GPSFixedBaseEcef.h"

#include <QtCore/QScopedValueRollback>

#include "GPSProtocolMath.h"
#include "RTKSettings.h"

GPSFixedBaseEcef::GPSFixedBaseEcef(QObject* parent)
    : QObject(parent)
{
    const auto describe = [this](Fact& fact, const QString& label) {
        auto* const metaData = new FactMetaData(FactMetaData::valueTypeDouble, fact.name(), this);
        metaData->setLabel(label);
        metaData->setShortDescription(label);
        // No unit: one would follow the application's distance unit, and a data sheet's coordinates are in metres.
        metaData->setDecimalPlaces(4);
        metaData->setRawMin(-GPSProtocolMath::EARTH_SURFACE_MAX_RADIUS_METERS);
        metaData->setRawMax(GPSProtocolMath::EARTH_SURFACE_MAX_RADIUS_METERS);
        fact.setMetaData(metaData);
        (void) connect(&fact, &Fact::rawValueChanged, this, [this]() {
            if (!_updating) {
                _setDirty(true);
            }
        });
    };
    describe(_xFact, tr("Base Position X (ECEF, m)"));
    describe(_yFact, tr("Base Position Y (ECEF, m)"));
    describe(_zFact, tr("Base Position Z (ECEF, m)"));
}

void GPSFixedBaseEcef::setSettings(RTKSettings* settings)
{
    if (settings == _settings) {
        return;
    }
    if (_settings) {
        (void) _settings->disconnect(this);
    }
    _settings = settings;
    if (settings) {
        (void) connect(settings, &RTKSettings::fixedBasePositionChanged, this, &GPSFixedBaseEcef::reset);
    }
    reset();
    emit settingsChanged();
}

void GPSFixedBaseEcef::reset()
{
    if (_updating) {
        return;
    }
    const QScopedValueRollback updating(_updating, true);
    const auto site = _settings ? _settings->fixedBasePosition() : RTKBaseSite{};
    const auto ecef = GPSProtocolMath::toEcef({site.latitude, site.longitude, site.altitude});
    _xFact.setRawValue(ecef.x);
    _yFact.setRawValue(ecef.y);
    _zFact.setRawValue(ecef.z);
    _setDirty(false);
}

bool GPSFixedBaseEcef::apply()
{
    if (!_settings || _updating || !_dirty) {
        return false;
    }
    const GPSProtocolMath::Ecef ecef{_xFact.rawValue().toDouble(), _yFact.rawValue().toDouble(), _zFact.rawValue().toDouble()};
    if (!GPSProtocolMath::nearEarthSurface(ecef)) {
        return false;
    }
    const auto position = GPSProtocolMath::fromEcef(ecef);
    auto site = _settings->fixedBasePosition();
    site.latitude = position.latitudeDegrees;
    site.longitude = position.longitudeDegrees;
    site.altitude = position.altitudeMeters;
    {
        const QScopedValueRollback updating(_updating, true);
        if (!_settings->setFixedBasePosition(site)) {
            return false;
        }
    }
    reset();
    return true;
}

void GPSFixedBaseEcef::_setDirty(bool dirty)
{
    if (_dirty != dirty) {
        _dirty = dirty;
        emit dirtyChanged();
    }
}
