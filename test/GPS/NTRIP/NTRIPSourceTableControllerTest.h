#pragma once

#include "UnitTest.h"

class NTRIPSourceTableControllerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _invalidConfigReportsError_data();
    void _invalidConfigReportsError();
    void _fetchWarnsForPlaintextCredentials();
    void _sourceTableSizeLimit_data();
    void _sourceTableSizeLimit();
    void _casterChangedDuringModelReset_data();
    void _casterChangedDuringModelReset();
    void _fetchErrorInvalidatesCache();
    void _fetchReportsHttpError_data();
    void _fetchReportsHttpError();
    void _fetchTimeoutRestartsOnData();
    void _mountpointFilterNarrowsTheModel();
    void _cacheTtlPreventsFetch();
    void _invalidFetchRetiresPendingFetch();
    void _sourceTableSuccessAndCache();
    void _tableWithoutMountpoints_data();
    void _tableWithoutMountpoints();
    void _tableWithoutTerminator_data();
    void _tableWithoutTerminator();
    void _terminatorIsAWholeLine_data();
    void _terminatorIsAWholeLine();
    void _terminatorWithoutLineEnding_data();
    void _terminatorWithoutLineEnding();
    void _sourceTablePublishesSortedRowsOnce();
    void _v1SourceTable_data();
    void _v1SourceTable();
    void _sourceTableIdentity_data();
    void _sourceTableIdentity();
    void _abortCallbackSupersedesReplacement();
    void _socketAbortCallbackRetiresAttempt_data();
    void _socketAbortCallbackRetiresAttempt();
    void _fetchNotificationReentry_data();
    void _fetchNotificationReentry();
};
