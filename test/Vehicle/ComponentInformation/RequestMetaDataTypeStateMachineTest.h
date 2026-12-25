#pragma once

#include "BaseClasses/VehicleTest.h"

namespace TestFixtures {

class LocalHttpTestServer;

}

class RequestMetaDataTypeStateMachineTest : public VehicleTest
{
    Q_OBJECT

private slots:
    void _disconnectDuringRequestIsNoFailure();
    void _typeToStringReflectsRequestedType();
    void _requestCompleteEmittedForGeneral();
    void _requestCompleteEmittedForParameter();
    void _sequentialRequestsReuseMachine();
    UT_PARAMETERIZED_TEST(_missingMetadataDoesNotWarn);
    void _requestSkipsCompInfoOnHighLatencyLink();
    void _requestUsesCachedMetadataForParameter();
    void _compressedMetadataLeavesNoTemporaryFiles();
    void _slowFtpDownloadAbortsEarly();
    UT_PARAMETERIZED_TEST(_metadataUriFillsItsField);
    void _downloadEndsWithItsState();
    void _httpDownloadEndsWithItsState();
    void _downloadThatCannotStartLeavesTheOneInProgress();
    UT_PARAMETERIZED_TEST(_metadataUriNamingALocalFileIsNotRead);
    UT_PARAMETERIZED_TEST(_metadataIsTranslatedForSystemLocale);
    void _translationDownloadEndsWithItsState();
    void _answerAfterRequestTimeoutIsNotUsed();

private:
    /// Gives the parameter metadata of the vehicle a file to download from @a metadataServer, and from
    /// @a summaryServer a translation summary that names @a translationUrl for the system locale
    void _setUpTranslatedParameterMetadata(TestFixtures::LocalHttpTestServer& metadataServer, TestFixtures::LocalHttpTestServer& summaryServer, const QString& translationUrl);
};
