#include "GPSReceiverFactGroup.h"

#include <cmath>
#include <limits>
#include <utility>

#include "GPSReceiverConfig.h"

GPSReceiverFactGroup::GPSReceiverFactGroup(QObject* parent)
    : FactGroup(1000, QStringLiteral(":/json/GPS/GPSReceiverFact.json"), parent)
{
    _addFact(&_currentDurationFact);
    _addFact(&_currentAccuracyFact);
    _addFact(&_targetDurationFact);
    _addFact(&_targetAccuracyFact);
    _addFact(&_validFact);
    _addFact(&_activeFact);
    _addFact(&_numSatellitesFact);
    _addFact(&_numSatellitesUsedFact);
    _addFact(&_fixTypeFact);
    _addFact(&_jammingStateFact);
    _addFact(&_spoofingStateFact);
    _addFact(&_antennaStateFact);

    for (Fact* fact : {&_jammingStateFact, &_spoofingStateFact, &_antennaStateFact}) {
        connect(fact, &Fact::rawValueChanged, this, &GPSReceiverFactGroup::_updateReceiverWarning);
    }
    _reset();
}

void GPSReceiverFactGroup::_update(quint64 generation, Fact& fact, const QVariant& value)
{
    // An earlier rawValueChanged handler may have reset the receiver in the middle of this report.
    if (generation != _generation) {
        return;
    }
    // Unavailable values stay NaN; rewriting NaN would report a change, as NaN never equals itself.
    if (!std::isnan(value.toDouble()) || !std::isnan(fact.rawValue().toDouble())) {
        fact.setRawValue(value);
    }
}

void GPSReceiverFactGroup::_restoreDefaults(std::initializer_list<Fact*> facts)
{
    const quint64 generation = _generation;
    for (Fact* fact : facts) {
        _update(generation, *fact, fact->rawDefaultValue());
    }
}

void GPSReceiverFactGroup::_publish(quint64 generation, std::initializer_list<Fact*> facts)
{
    for (Fact* fact : facts) {
        if (generation != _generation) {
            return;
        }
        fact->sendDeferredValueChangedSignal();
    }
}

void GPSReceiverFactGroup::_publishSurvey(quint64 generation)
{
    // Keep the progress rows in step with status and save eligibility without flushing other telemetry.
    _publish(generation, {&_targetDurationFact, &_targetAccuracyFact, &_currentDurationFact, &_currentAccuracyFact, &_validFact, &_activeFact});
}

void GPSReceiverFactGroup::_setConfigured(const GPSBaseStationConfig::SurveyIn& targets)
{
    const quint64 generation = _generation;
    _update(generation, _targetDurationFact, static_cast<qint64>(targets.duration.count()));
    _update(generation, _targetAccuracyFact, targets.accuracyMeters > 0 ? targets.accuracyMeters : qQNaN());
    _publishSurvey(generation);
    if (generation == _generation) {
        _setTelemetryAvailable(true);
    }
}

void GPSReceiverFactGroup::_setSurvey(const GPSSurveyReport& report)
{
    const quint64 generation = _generation;
    const quint64 reportId = ++_surveyReportId;
    const double accuracy = report.meanAccuracyMeters.value_or(qQNaN());
    std::optional<GPSBaseStationConfig::Fixed> base;
    QGeoCoordinate position;
    QString saveProblem;
    if (report.isComplete()) {
        position = QGeoCoordinate(report.position.latitudeDegrees, report.position.longitudeDegrees, report.position.altitudeMeters);
        const bool accuracyKnown = std::isfinite(accuracy) && accuracy >= 0;
        if (accuracyKnown && accuracy <= (std::numeric_limits<float>::max)()) {
            const GPSBaseStationConfig::Fixed fixed{.position = report.position, .accuracyMeters = static_cast<float>(accuracy)};
            if (gpsValidateBaseStationConfig({.mode = fixed}) == GPSReceiverConfigError::None) {
                base = fixed;
            }
        }
        if (!position.isValid()) {
            saveProblem = tr("Survey complete. Saving requires valid coordinates.");
        } else if (!std::isfinite(position.altitude())) {
            saveProblem = tr("Survey complete. Saving requires an ellipsoid height.");
        } else if (!accuracyKnown) {
            saveProblem = tr("Survey complete. Saving requires a valid accuracy estimate.");
        } else if (!base) {
            saveProblem = tr("Survey complete. The height or accuracy is outside the supported range for a fixed base.");
        }
    }
    // An observer of the first Fact can synchronously save the position.
    _setCurrentBasePosition(base, position, saveProblem);
    const std::pair<Fact*, QVariant> fields[] = {
        {&_currentDurationFact, static_cast<qint64>(report.duration.count())},
        {&_currentAccuracyFact, accuracy},
        {&_validFact, report.valid},
        {&_activeFact, report.active},
    };
    for (const auto& [fact, value] : fields) {
        // A callback can deliver a newer survey even within the same receiver session.
        if (reportId != _surveyReportId) {
            return;
        }
        _update(generation, *fact, value);
    }
    _publishSurvey(generation);
}

void GPSReceiverFactGroup::_setSatellites(const GPSSatelliteReport& report)
{
    const quint64 generation = _generation;
    _update(generation, _numSatellitesFact, report.inView.value_or(-1));
    _update(generation, _numSatellitesUsedFact, report.used.value_or(-1));
    _setSatelliteDetails(generation, report);
}

void GPSReceiverFactGroup::_setSatelliteDetails(quint64 generation, const GPSSatelliteReport& report)
{
    if (generation != _generation) {
        return;
    }
    const bool systemsChanged = _constellations != report.constellations;
    const bool skyChanged = _satellites != report.satellites;
    _constellations = report.constellations;
    _satellites = report.satellites;
    if (systemsChanged) {
        // Show the totals with their breakdown even between telemetry ticks.
        _publish(generation, {&_numSatellitesFact, &_numSatellitesUsedFact});
        if (generation != _generation) {
            return;
        }
        emit constellationsChanged();
    }
    if (skyChanged && generation == _generation) {
        emit satellitesChanged();
    }
}

void GPSReceiverFactGroup::_setSolution(GPSFixQuality fixType, const GPSIntegrityReport& integrity)
{
    const quint64 generation = _generation;
    _update(generation, _fixTypeFact, static_cast<int>(fixType));
    _update(generation, _jammingStateFact, static_cast<int>(integrity.jamming.state));
    _update(generation, _spoofingStateFact, static_cast<int>(integrity.spoofing.state));
    _update(generation, _antennaStateFact, static_cast<int>(integrity.antenna.state));
}

void GPSReceiverFactGroup::_clearSolution()
{
    const quint64 generation = _generation;
    const auto solution = {&_numSatellitesFact, &_numSatellitesUsedFact, &_fixTypeFact, &_jammingStateFact, &_spoofingStateFact, &_antennaStateFact};
    _restoreDefaults(solution);
    _setSatelliteDetails(generation, {});
    // The status and detected protocol change immediately, ahead of the next telemetry tick.
    _publish(generation, solution);
}

void GPSReceiverFactGroup::_reset()
{
    const quint64 generation = ++_generation;
    _setCurrentBasePosition(std::nullopt);
    if (generation == _generation) {
        _restoreDefaults({&_currentDurationFact, &_currentAccuracyFact, &_targetDurationFact, &_targetAccuracyFact, &_validFact, &_activeFact, &_numSatellitesFact,
                          &_numSatellitesUsedFact, &_fixTypeFact, &_jammingStateFact, &_spoofingStateFact, &_antennaStateFact});
        _setSatelliteDetails(generation, {});
        _publishSurvey(generation);
    }
    if (generation == _generation) {
        _setTelemetryAvailable(false);
    }
}

void GPSReceiverFactGroup::_updateReceiverWarning()
{
    using JammingState = GPSIntegrityReport::JammingState;
    using SpoofingState = GPSIntegrityReport::SpoofingState;
    using AntennaState = GPSIntegrityReport::AntennaState;
    const int jamming = _jammingStateFact.rawValue().toInt();
    const int spoofing = _spoofingStateFact.rawValue().toInt();
    const int antenna = _antennaStateFact.rawValue().toInt();
    const bool warning = jamming == static_cast<int>(JammingState::Warning) || jamming == static_cast<int>(JammingState::Critical) ||
        spoofing == static_cast<int>(SpoofingState::Indicated) || spoofing == static_cast<int>(SpoofingState::Multiple) || antenna == static_cast<int>(AntennaState::Open) ||
        antenna == static_cast<int>(AntennaState::Short);
    if (std::exchange(_receiverWarning, warning) != warning) {
        emit receiverWarningChanged();
    }
}

void GPSReceiverFactGroup::_setCurrentBasePosition(const std::optional<GPSBaseStationConfig::Fixed>& base, const QGeoCoordinate& position, const QString& saveProblem)
{
    const bool surveyChanged = _surveyPosition != position || _surveySaveProblem != saveProblem;
    if (_currentBasePosition == base && !surveyChanged) {
        return;
    }
    const bool notify = surveyChanged || _saveState != SaveState::Unsaved || canSaveCurrentBasePosition() != base.has_value();
    ++_basePositionRevision;
    _currentBasePosition = base;
    _surveyPosition = position;
    _surveySaveProblem = saveProblem;
    _saveState = SaveState::Unsaved;
    if (notify) {
        emit currentBasePositionChanged();
    }
}

void GPSReceiverFactGroup::_setBasePositionSaveResult(quint64 revision, bool saved)
{
    const SaveState state = saved ? SaveState::Saved : SaveState::Failed;
    if (_basePositionRevision == revision && _saveState != state) {
        _saveState = state;
        emit currentBasePositionChanged();
    }
}
