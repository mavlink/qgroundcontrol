#pragma once

#include <initializer_list>
#include <optional>

#include <QtPositioning/QGeoCoordinate>
#include <QtQmlIntegration/qqmlintegration.h>

#include "FactGroup.h"
#include "GPSReceiverConfig.h"
#include "GPSReceiverReports.h"

/// The local receiver's status as Facts. Raw values notify when written. QML receives survey and sky updates with
/// their reports and other telemetry at most once a second. telemetryAvailable follows whether configuration finished.
class GPSReceiverFactGroup : public FactGroup
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by GPSReceiver")

    // clang-format off
    Q_PROPERTY(Fact* currentDuration   READ currentDuration   CONSTANT FINAL)
    Q_PROPERTY(Fact* currentAccuracy   READ currentAccuracy   CONSTANT FINAL)
    Q_PROPERTY(Fact* targetDuration    READ targetDuration    CONSTANT FINAL)
    Q_PROPERTY(Fact* targetAccuracy    READ targetAccuracy    CONSTANT FINAL)
    Q_PROPERTY(Fact* valid             READ valid             CONSTANT FINAL)
    Q_PROPERTY(Fact* active            READ active            CONSTANT FINAL)
    Q_PROPERTY(Fact* numSatellites     READ numSatellites     CONSTANT FINAL)
    Q_PROPERTY(Fact* numSatellitesUsed READ numSatellitesUsed CONSTANT FINAL)
    Q_PROPERTY(Fact* fixType           READ fixType           CONSTANT FINAL)
    Q_PROPERTY(Fact* jammingState      READ jammingState      CONSTANT FINAL)
    Q_PROPERTY(Fact* spoofingState     READ spoofingState     CONSTANT FINAL)
    Q_PROPERTY(Fact* antennaState      READ antennaState      CONSTANT FINAL)

    Q_PROPERTY(bool canSaveCurrentBasePosition READ canSaveCurrentBasePosition NOTIFY currentBasePositionChanged FINAL)
    Q_PROPERTY(QString surveySaveProblem       READ surveySaveProblem          NOTIFY currentBasePositionChanged FINAL)
    Q_PROPERTY(QGeoCoordinate surveyPosition READ surveyPosition NOTIFY currentBasePositionChanged FINAL)
    /// The current base position was saved to the settings since the survey that produced it started.
    Q_PROPERTY(bool currentBasePositionSaved   READ currentBasePositionSaved   NOTIFY currentBasePositionChanged FINAL)
    Q_PROPERTY(bool basePositionSaveFailed     READ basePositionSaveFailed     NOTIFY currentBasePositionChanged FINAL)
    Q_PROPERTY(bool receiverWarning            READ receiverWarning            NOTIFY receiverWarningChanged     FINAL)

    Q_PROPERTY(QList<GPSConstellationCount> constellations READ constellations NOTIFY constellationsChanged FINAL)
    Q_PROPERTY(QList<GPSSatellite>          satellites     READ satellites     NOTIFY satellitesChanged     FINAL)
    // clang-format on

    friend class GPSReceiver;
    friend class GPSManager;

public:
    Fact* currentDuration() { return &_currentDurationFact; }

    Fact* currentAccuracy() { return &_currentAccuracyFact; }

    Fact* targetDuration() { return &_targetDurationFact; }

    Fact* targetAccuracy() { return &_targetAccuracyFact; }

    Fact* valid() { return &_validFact; }

    Fact* active() { return &_activeFact; }

    Fact* numSatellites() { return &_numSatellitesFact; }

    Fact* numSatellitesUsed() { return &_numSatellitesUsedFact; }

    const QList<GPSConstellationCount>& constellations() const { return _constellations; }

    const QList<GPSSatellite>& satellites() const { return _satellites; }

    Fact* fixType() { return &_fixTypeFact; }

    Fact* jammingState() { return &_jammingStateFact; }

    Fact* spoofingState() { return &_spoofingStateFact; }

    Fact* antennaState() { return &_antennaStateFact; }

    /// A completed survey with usable coordinates and a known accuracy. Active surveys cannot be saved.
    std::optional<GPSBaseStationConfig::Fixed> currentBasePosition() const { return _currentBasePosition; }

    bool canSaveCurrentBasePosition() const { return _currentBasePosition.has_value(); }

    /// Why a completed survey cannot be saved; empty while it can be, or without a completed survey.
    QString surveySaveProblem() const { return _surveySaveProblem; }

    /// A completed report can supply coordinates even when it lacks the height or accuracy needed to save.
    QGeoCoordinate surveyPosition() const { return _surveyPosition; }

    bool currentBasePositionSaved() const { return _saveState == SaveState::Saved; }

    bool basePositionSaveFailed() const { return _saveState == SaveState::Failed; }

    /// Jamming at Warning or Critical, any spoofing indication, or an open or shorted antenna.
    bool receiverWarning() const { return _receiverWarning; }

signals:
    void currentBasePositionChanged();
    void receiverWarningChanged();
    void constellationsChanged();
    void satellitesChanged();

private:
    /// Starts with no receiver: every Fact at its metadata default.
    explicit GPSReceiverFactGroup(QObject* parent);

    // Written by GPSReceiver.
    void _setSurvey(const GPSSurveyReport& report);
    void _setSatellites(const GPSSatelliteReport& report);
    void _setSatelliteDetails(quint64 generation, const GPSSatelliteReport& report);
    void _setSolution(GPSFixQuality fixType, const GPSIntegrityReport& integrity);
    /// Immediately retire the fix, satellites and integrity of a stale or replaced input.
    void _clearSolution();
    /// Restores the status of no receiver.
    void _reset();

    void _setConfigured(const GPSBaseStationConfig::SurveyIn& targets);
    void _publish(quint64 generation, std::initializer_list<Fact*> facts);
    void _publishSurvey(quint64 generation);

    void _update(quint64 generation, Fact& fact, const QVariant& value);
    void _restoreDefaults(std::initializer_list<Fact*> facts);
    void _setCurrentBasePosition(const std::optional<GPSBaseStationConfig::Fixed>& base, const QGeoCoordinate& position = {}, const QString& saveProblem = {});
    void _setBasePositionSaveResult(quint64 revision, bool saved);
    void _updateReceiverWarning();

    enum class SaveState
    {
        Unsaved,
        Saved,
        Failed,
    };

    std::optional<GPSBaseStationConfig::Fixed> _currentBasePosition;
    QList<GPSConstellationCount> _constellations;
    QList<GPSSatellite> _satellites;
    QGeoCoordinate _surveyPosition;
    QString _surveySaveProblem;
    SaveState _saveState = SaveState::Unsaved;
    bool _receiverWarning = false;
    quint64 _generation = 0;
    quint64 _surveyReportId = 0;
    quint64 _basePositionRevision = 0;

    Fact _currentDurationFact = Fact(0, QStringLiteral("currentDuration"), FactMetaData::valueTypeDouble);
    Fact _currentAccuracyFact = Fact(0, QStringLiteral("currentAccuracy"), FactMetaData::valueTypeDouble);
    Fact _targetDurationFact = Fact(0, QStringLiteral("targetDuration"), FactMetaData::valueTypeDouble);
    Fact _targetAccuracyFact = Fact(0, QStringLiteral("targetAccuracy"), FactMetaData::valueTypeDouble);
    Fact _validFact = Fact(0, QStringLiteral("valid"), FactMetaData::valueTypeBool);
    Fact _activeFact = Fact(0, QStringLiteral("active"), FactMetaData::valueTypeBool);
    Fact _numSatellitesFact = Fact(0, QStringLiteral("numSatellites"), FactMetaData::valueTypeInt32);
    Fact _numSatellitesUsedFact = Fact(0, QStringLiteral("numSatellitesUsed"), FactMetaData::valueTypeInt32);
    Fact _fixTypeFact = Fact(0, QStringLiteral("fixType"), FactMetaData::valueTypeUint32);
    Fact _jammingStateFact = Fact(0, QStringLiteral("jammingState"), FactMetaData::valueTypeUint8);
    Fact _spoofingStateFact = Fact(0, QStringLiteral("spoofingState"), FactMetaData::valueTypeUint8);
    Fact _antennaStateFact = Fact(0, QStringLiteral("antennaState"), FactMetaData::valueTypeUint8);
};
