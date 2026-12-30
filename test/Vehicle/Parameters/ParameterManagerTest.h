#pragma once

#include "BaseClasses/VehicleTestManualConnect.h"
#include "MockLink.h"

class ParameterManagerTest : public VehicleTestManualConnect
{
    Q_OBJECT

private slots:
    UT_PARAMETERIZED_TEST(_parameterLoadSucceeds);
    void _requestListNoResponse();
    void _unrequestedParamBeforeListResponseIsDisregarded();
    void _requestListMissingParamFail();
    UT_PARAMETERIZED_TEST(_requestListNonDefaultComponentFailure);
    void _requestListNonDefaultComponentDoesNotGateReady();
    void _refreshAllViaFtpKeepsProgressDownForBackgroundComponent();
    void _requestListSharedIndexAcrossComponents();
    void _paramWriteNoAckRetry();
    void _paramWriteNoAckPermanent();
    void _paramWriteUInt8();
    void _paramWriteUInt16();
    void _paramReadFirstAttemptNoResponseRetry_data();
    void _paramReadFirstAttemptNoResponseRetry();
    void _paramReadNoResponse();
    void _requestStateMachineDeletedWhenFinished_data();
    void _requestStateMachineDeletedWhenFinished();
    void _paramWriteParamError();
    void _paramReadParamError_data();
    void _paramReadParamError();
    void _rebootRequiredNotice_data();
    void _rebootRequiredNotice();
    void _offlineEditingParamsAcceptDefaultColumn_data();
    void _offlineEditingParamsAcceptDefaultColumn();
    void _FTPnoFailure_data();
    void _FTPnoFailure();
    void _FTPChangeParam();
    void _apmResetToDefaultsRestoresFirmwareDefaults();
    void _FTPRequestsHeartbeatComponentParams_data();
    void _FTPRequestsHeartbeatComponentParams();
    void _bulkRefreshExactNamesAllSucceed();
    void _bulkRefreshPrefixExpansion();
    void _bulkRefreshUnknownNameSkipped();
    void _bulkRefreshRetrySucceeds();
    void _bulkRefreshAllRetriesExhausted();

private:
    void _ignoreParamResponseTimeouts();
    void _expectIndexLoadFailureWarning();
    Vehicle* _connectAndWaitForVehicle(MockConfiguration::FailureMode_t failureMode);
    static int _readCountForComponent(const QList<QPair<int, int>>& readLog, int componentId);
    void _finishIndexRetries(ManualScheduler& clock);
    void _setParamWithFailureMode(MockLink::ParamSetFailureMode_t failureMode, bool expectSuccess, const QString& paramName, MAV_AUTOPILOT autopilot);
    /// Lets the attempt of each outstanding request end at its ack timeout, once the vehicle has received
    /// @a receivedCount messages with @a requestMessageId and so has left the last of them unanswered
    void _expireAckTimeout(ManualScheduler& clock, uint32_t requestMessageId, int receivedCount);
};
