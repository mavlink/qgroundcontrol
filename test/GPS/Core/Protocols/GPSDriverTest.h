#pragma once

#include "Protocols/Support/GPSProtocolTestBase.h"

/// The GPSDriver facade on a scripted transport: receiver families, configuration deadlines and
/// evidence, validation before I/O, receive outcomes, automatic detection and satellite expiry.
class GPSDriverTest : public GPSProtocolTestBase
{
    Q_OBJECT

private slots:
    void _ashtechSatelliteSnapshots();
    void _nativeIntegrityProvenance();
    void _femtoSatelliteUsage();
    void _receiveOutcomes();
    void _correctionsFollowBaseValidity_data();
    void _correctionsFollowBaseValidity();
    void _passiveCorrectionsWithoutBase();
    void _passiveFirstReports();
    void _passiveSwitchClearsSatellites();
    void _passiveSwitchClearsIntegrity();
    void _heading();
    void _fixedTrimbleCorrectionsDuringActivation();
    void _rtcmActivationRejected();
    void _configurationDeadline_data();
    void _configurationDeadline();
    void _configurationWriteEvidence_data();
    void _configurationWriteEvidence();
    void _surveyInspection();
    void _ubloxRoleTransition_data();
    void _ubloxRoleTransition();
    void _setUpPosition_data();
    void _setUpPosition();
    void _cancelFixedBaseCheck_data();
    void _cancelFixedBaseCheck();
    void _invalidConfiguration_data();
    void _invalidConfiguration();
    void _nativeConfigurationRejectedBeforeIo_data();
    void _nativeConfigurationRejectedBeforeIo();
    void _automaticDetection_data();
    void _automaticDetection();
    void _expectedReceiver_data();
    void _expectedReceiver();
    void _automaticFemtoFixedBase();
    void _automaticDetectionCancelled();
    void _detectionFailure();
    void _detectionSkipsRefusedRate();
    void _mismatchHint_data();
    void _mismatchHint();
    void _satelliteExpiry_data();
    void _satelliteExpiry();
    void _satelliteUsageSources();
    void _gnsSatelliteUsage();
    void _unchangedSatelliteCountAfterSilence();
    void _satelliteUsageOrder_data();
    void _satelliteUsageOrder();
    void _repeatedSatelliteLoss();
    void _combinedSatelliteReports_data();
    void _combinedSatelliteReports();
    void _overlappingSatelliteReports_data();
    void _overlappingSatelliteReports();
    void _combinedSatelliteFallback();
};
