#include "GPSFixedBaseEcef.h"

#include <QtCore/QScopedValueRollback>

#include "GPSProtocolMath.h"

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
                _updatePreview(true);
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
    _updatePreview(false);
    emit axesReset();
}

bool GPSFixedBaseEcef::apply()
{
    if (!_settings || _updating || !_preview) {
        return false;
    }
    {
        const QScopedValueRollback updating(_updating, true);
        if (!_settings->setFixedBasePosition(*_preview)) {
            return false;
        }
    }
    reset();
    return true;
}

void GPSFixedBaseEcef::_updatePreview(bool dirty)
{
    std::optional<RTKBaseSite> next;
    const GPSProtocolMath::Ecef ecef{_xFact.rawValue().toDouble(), _yFact.rawValue().toDouble(), _zFact.rawValue().toDouble()};
    if (dirty && _settings && GPSProtocolMath::nearEarthSurface(ecef)) {
        const auto position = GPSProtocolMath::fromEcef(ecef);
        next = _settings->fixedBasePosition();
        next->latitude = position.latitudeDegrees;
        next->longitude = position.longitudeDegrees;
        next->altitude = static_cast<float>(position.altitudeMeters);
    }
    if (_preview != next) {
        _preview = next;
        emit previewChanged();
    }
    if (_dirty != dirty) {
        _dirty = dirty;
        emit dirtyChanged();
    }
}
