#pragma once

#include "FactGroup.h"

class VehicleFactGroup : public FactGroup
{
    Q_OBJECT

    // clang-format off
    Q_PROPERTY(Fact* roll                   READ roll                   CONSTANT)
    Q_PROPERTY(Fact* pitch                  READ pitch                  CONSTANT)
    Q_PROPERTY(Fact* heading                READ heading                CONSTANT)
    Q_PROPERTY(Fact* headingSetpoint        READ headingSetpoint        CONSTANT)
    Q_PROPERTY(Fact* courseSetpoint         READ courseSetpoint         CONSTANT)
    Q_PROPERTY(Fact* rollRate               READ rollRate               CONSTANT)
    Q_PROPERTY(Fact* pitchRate              READ pitchRate              CONSTANT)
    Q_PROPERTY(Fact* yawRate                READ yawRate                CONSTANT)
    Q_PROPERTY(Fact* groundSpeed            READ groundSpeed            CONSTANT)
    Q_PROPERTY(Fact* groundSpeedSetpoint    READ groundSpeedSetpoint    CONSTANT)
    Q_PROPERTY(Fact* speedError             READ speedError             CONSTANT)
    Q_PROPERTY(Fact* airSpeed               READ airSpeed               CONSTANT)
    Q_PROPERTY(Fact* airSpeedSetpoint       READ airSpeedSetpoint       CONSTANT)
    Q_PROPERTY(Fact* climbRate              READ climbRate              CONSTANT)
    Q_PROPERTY(Fact* altitudeRelative       READ altitudeRelative       CONSTANT)
    Q_PROPERTY(Fact* altitudeAMSL           READ altitudeAMSL           CONSTANT)
    Q_PROPERTY(Fact* altitudeAboveTerr      READ altitudeAboveTerr      CONSTANT)
    Q_PROPERTY(Fact* altitudeTuning         READ altitudeTuning         CONSTANT)
    Q_PROPERTY(Fact* altitudeTuningSetpoint READ altitudeTuningSetpoint CONSTANT)
    Q_PROPERTY(Fact* xTrackError            READ xTrackError            CONSTANT)
    Q_PROPERTY(Fact* rangeFinderDist        READ rangeFinderDist        CONSTANT)
    Q_PROPERTY(Fact* flightDistance         READ flightDistance         CONSTANT)
    Q_PROPERTY(Fact* distanceToHome         READ distanceToHome         CONSTANT)
    Q_PROPERTY(Fact* timeToHome             READ timeToHome             CONSTANT)
    Q_PROPERTY(Fact* missionItemIndex       READ missionItemIndex       CONSTANT)
    Q_PROPERTY(Fact* headingToNextWP        READ headingToNextWP        CONSTANT)
    Q_PROPERTY(Fact* distanceToNextWP       READ distanceToNextWP       CONSTANT)
    Q_PROPERTY(Fact* headingToHome          READ headingToHome          CONSTANT)
    Q_PROPERTY(Fact* headingFromHome        READ headingFromHome        CONSTANT)
    Q_PROPERTY(Fact* headingFromGCS         READ headingFromGCS         CONSTANT)
    Q_PROPERTY(Fact* distanceToGCS          READ distanceToGCS          CONSTANT)
    Q_PROPERTY(Fact* hobbs                  READ hobbs                  CONSTANT)
    Q_PROPERTY(Fact* throttlePct            READ throttlePct            CONSTANT)
    Q_PROPERTY(Fact* imuTemp                READ imuTemp                CONSTANT)
    Q_PROPERTY(Fact* rcRSSI                 READ rcRSSI                 CONSTANT)
    // clang-format on

public:
    explicit VehicleFactGroup(QObject* parent = nullptr);

    Fact* roll() { return &_rollFact; }
    Fact* pitch() { return &_pitchFact; }
    Fact* heading() { return &_headingFact; }
    Fact* headingSetpoint() { return &_headingSetpointFact; }
    Fact* courseSetpoint() { return &_courseSetpointFact; }
    Fact* rollRate() { return &_rollRateFact; }
    Fact* pitchRate() { return &_pitchRateFact; }
    Fact* yawRate() { return &_yawRateFact; }
    Fact* airSpeed() { return &_airSpeedFact; }
    Fact* airSpeedSetpoint() { return &_airSpeedSetpointFact; }
    Fact* groundSpeed() { return &_groundSpeedFact; }
    Fact* groundSpeedSetpoint() { return &_groundSpeedSetpointFact; }
    Fact* speedError() { return &_speedErrorFact; }
    Fact* climbRate() { return &_climbRateFact; }
    Fact* altitudeRelative() { return &_altitudeRelativeFact; }
    Fact* altitudeAMSL() { return &_altitudeAMSLFact; }
    Fact* altitudeAboveTerr() { return &_altitudeAboveTerrFact; }
    Fact* altitudeTuning() { return &_altitudeTuningFact; }
    Fact* altitudeTuningSetpoint() { return &_altitudeTuningSetpointFact; }
    Fact* xTrackError() { return &_xTrackErrorFact; }
    Fact* rangeFinderDist() { return &_rangeFinderDistFact; }
    Fact* flightDistance() { return &_flightDistanceFact; }
    Fact* distanceToHome() { return &_distanceToHomeFact; }
    Fact* timeToHome() { return &_timeToHomeFact; }
    Fact* missionItemIndex() { return &_missionItemIndexFact; }
    Fact* headingToNextWP() { return &_headingToNextWPFact; }
    Fact* distanceToNextWP() { return &_distanceToNextWPFact; }
    Fact* headingToHome() { return &_headingToHomeFact; }
    Fact* headingFromHome() { return &_headingFromHomeFact; }
    Fact* headingFromGCS() { return &_headingFromGCSFact; }
    Fact* distanceToGCS() { return &_distanceToGCSFact; }
    Fact* hobbs() { return &_hobbsFact; }
    Fact* throttlePct() { return &_throttlePctFact; }
    Fact* imuTemp() { return &_imuTempFact; }
    Fact* rcRSSI() { return &_rcRSSIFact; }

    void handleMessage(Vehicle* vehicle, const mavlink_message_t& message) override;

    /// Write a raw RSSI sample (0-100, or 255 for invalid) through the low-pass filter
    /// into the rcRSSI Fact. Called by Vehicle when an RC_CHANNELS message arrives.
    void updateRCRSSI(uint8_t rssi);

protected:
    void _handleAttitude(Vehicle* vehicle, const mavlink_message_t& message);
    void _handleAttitudeQuaternion(Vehicle* vehicle, const mavlink_message_t& message);
    void _handleAltitude(const mavlink_message_t& message);
    void _handleVfrHud(const mavlink_message_t& message);
    void _handleRawImuTemp(const mavlink_message_t& message);
    void _handleNavControllerOutput(const mavlink_message_t& message);
    void _handleRangefinder(const mavlink_message_t& message);
    /// Setpoints from a NAV_CONTROLLER_OUTPUT sender which fills in setpoint_flags
    void _updateNavControllerSetpoints(uint8_t flags, uint8_t speedType, uint16_t navHeading, uint16_t navCourse, float navAlt, float navSpeed, float navSpeedError);

    Fact _rollFact = Fact(0, QStringLiteral("roll"), FactMetaData::valueTypeDouble);
    Fact _pitchFact = Fact(0, QStringLiteral("pitch"), FactMetaData::valueTypeDouble);
    Fact _headingFact = Fact(0, QStringLiteral("heading"), FactMetaData::valueTypeDouble);
    Fact _headingSetpointFact = Fact(0, QStringLiteral("headingSetpoint"), FactMetaData::valueTypeDouble);
    Fact _courseSetpointFact = Fact(0, QStringLiteral("courseSetpoint"), FactMetaData::valueTypeDouble);
    Fact _rollRateFact = Fact(0, QStringLiteral("rollRate"), FactMetaData::valueTypeDouble);
    Fact _pitchRateFact = Fact(0, QStringLiteral("pitchRate"), FactMetaData::valueTypeDouble);
    Fact _yawRateFact = Fact(0, QStringLiteral("yawRate"), FactMetaData::valueTypeDouble);
    Fact _groundSpeedFact = Fact(0, QStringLiteral("groundSpeed"), FactMetaData::valueTypeDouble);
    Fact _groundSpeedSetpointFact = Fact(0, QStringLiteral("groundSpeedSetpoint"), FactMetaData::valueTypeDouble);
    Fact _speedErrorFact = Fact(0, QStringLiteral("speedError"), FactMetaData::valueTypeDouble);
    Fact _airSpeedFact = Fact(0, QStringLiteral("airSpeed"), FactMetaData::valueTypeDouble);
    Fact _airSpeedSetpointFact = Fact(0, QStringLiteral("airSpeedSetpoint"), FactMetaData::valueTypeDouble);
    Fact _climbRateFact = Fact(0, QStringLiteral("climbRate"), FactMetaData::valueTypeDouble);
    Fact _altitudeRelativeFact = Fact(0, QStringLiteral("altitudeRelative"), FactMetaData::valueTypeDouble);
    Fact _altitudeAMSLFact = Fact(0, QStringLiteral("altitudeAMSL"), FactMetaData::valueTypeDouble);
    Fact _altitudeAboveTerrFact = Fact(0, QStringLiteral("altitudeAboveTerr"), FactMetaData::valueTypeDouble);
    Fact _altitudeTuningFact = Fact(0, QStringLiteral("altitudeTuning"), FactMetaData::valueTypeDouble);
    Fact _altitudeTuningSetpointFact = Fact(0, QStringLiteral("altitudeTuningSetpoint"), FactMetaData::valueTypeDouble);
    Fact _xTrackErrorFact = Fact(0, QStringLiteral("xTrackError"), FactMetaData::valueTypeDouble);
    Fact _rangeFinderDistFact = Fact(0, QStringLiteral("rangeFinderDist"), FactMetaData::valueTypeFloat);
    Fact _flightDistanceFact = Fact(0, QStringLiteral("flightDistance"), FactMetaData::valueTypeDouble);
    Fact _flightTimeFact = Fact(0, QStringLiteral("flightTime"), FactMetaData::valueTypeElapsedTimeInSeconds);
    Fact _distanceToHomeFact = Fact(0, QStringLiteral("distanceToHome"), FactMetaData::valueTypeDouble);
    Fact _timeToHomeFact = Fact(0, QStringLiteral("timeToHome"), FactMetaData::valueTypeDouble);
    Fact _missionItemIndexFact = Fact(0, QStringLiteral("missionItemIndex"), FactMetaData::valueTypeUint16);
    Fact _headingToNextWPFact = Fact(0, QStringLiteral("headingToNextWP"), FactMetaData::valueTypeDouble);
    Fact _distanceToNextWPFact = Fact(0, QStringLiteral("distanceToNextWP"), FactMetaData::valueTypeDouble);
    Fact _headingToHomeFact = Fact(0, QStringLiteral("headingToHome"), FactMetaData::valueTypeDouble);
    Fact _headingFromHomeFact = Fact(0, QStringLiteral("headingFromHome"), FactMetaData::valueTypeDouble);
    Fact _headingFromGCSFact = Fact(0, QStringLiteral("headingFromGCS"), FactMetaData::valueTypeDouble);
    Fact _distanceToGCSFact = Fact(0, QStringLiteral("distanceToGCS"), FactMetaData::valueTypeDouble);
    Fact _hobbsFact = Fact(0, QStringLiteral("hobbs"), FactMetaData::valueTypeString);
    Fact _throttlePctFact = Fact(0, QStringLiteral("throttlePct"), FactMetaData::valueTypeUint16);
    Fact _imuTempFact = Fact(0, QStringLiteral("imuTemp"), FactMetaData::valueTypeInt16);
    Fact _rcRSSIFact = Fact(0, QStringLiteral("rcRSSI"), FactMetaData::valueTypeUint8);

    float _altitudeTuningOffset = qQNaN();

protected:
    bool _altitudeMessageAvailable = false;

private:
    void _handleAttitudeWorker(double rollRadians, double pitchRadians, double yawRadians);

    bool _receivingAttitudeQuaternion = false;

    // Set once a NAV_CONTROLLER_OUTPUT has had setpoint_flags, and never cleared: such a sender sends no flags while
    // it controls nothing, which is not the same as a sender that predates the setpoint fields
    bool _navControllerSetpointFlagsSeen = false;

    // Low-pass filter state for rcRSSI. 255 is the sentinel "invalid/uninitialized" value.
    double _rcRSSIStore = 255.0;
};
