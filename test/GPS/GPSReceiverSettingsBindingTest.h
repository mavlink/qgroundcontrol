#pragma once

#include "UnitTest.h"

/// The settings bindings: the receiver's configuration from its settings (mapping, roles, manufacturer capabilities,
/// consent and the effective connection), the NTRIP configuration, redacted logging and that every setting is bound.
class GPSReceiverSettingsBindingTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _baseReceiverManufacturers();
    void _capabilitiesFor_data();
    void _capabilitiesFor();
    void _receiverSettingsMapping_data();
    void _receiverSettingsMapping();
    void _configurationDiagnosticRetained_data();
    void _configurationDiagnosticRetained();
    void _receiverSettingsBinding();
#ifndef QGC_NO_SERIAL_LINK
    void _connectedSerialDeviceTakesPersistentName_data();
    void _connectedSerialDeviceTakesPersistentName();
    void _positionReceiverKeepsActiveSerialDevice();
    void _fixedRatePassiveUsb_data();
    void _fixedRatePassiveUsb();
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    void _baseReceiverFollowsUsbLink_data();
    void _baseReceiverFollowsUsbLink();
    void _sharedSerialHistoryFollowsSocket();
    void _positionReceiverFollowsUsbSocket();
#endif
#endif
    void _persistentConsentScope_data();
    void _persistentConsentScope();
    void _persistentConsentIsSpentOnConnect_data();
    void _persistentConsentIsSpentOnConnect();
    void _effectiveConnection_data();
    void _effectiveConnection();
    void _runtimeSettingsDoNotRequireAppRestart();
    void _ntripSettingsBinding();
    void _certificatePinWriteBackKeepsConnection();
    void _settingsLogRedactsSecrets_data();
    void _settingsLogRedactsSecrets();
    void _settingsBindingsCoverEveryFact_data();
    void _settingsBindingsCoverEveryFact();
};
