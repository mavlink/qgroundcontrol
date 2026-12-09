#pragma once

#include "UnitTest.h"

class LogFileParserTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _parseULogNumericTopicTest();
    void _parseULogArrayFieldTest();
    void _parseULogNestedArrayFieldTest();
    void _parseULogParameterTest();
    void _parseULogWarningEventTest();
    void _parseULogModeSegmentsTest();
    void _parseULogStaleInitialSamplesTest();
    void _parseULogDropoutTest();
    void _parseULogInvalidFileTest();
    void _parseDataFlashRegressionTest();
    void _parseDataFlashMultiInstanceTest();
    void _parseUnsupportedExtensionTest();
    void _fieldSamplesFilteredComprehensiveTest();
    void _gpsPathULogVehicleGlobalPositionTest();
    void _gpsPathULogVehicleGpsPositionLatDegTest();
    void _gpsPathULogVehicleGnssTest();
    void _gpsPathAPMDataFlashPOSTest();
    void _gpsPathAPMDataFlashMultiInstanceTest();
    void _gpsGroundPointIsFirstPointLoggedOnGround_data();
    void _gpsGroundPointIsFirstPointLoggedOnGround();
    void _gpsGroundPointIsOfLastParsedLog();
    void _startTimeAPMFromGwkGmsTest();
    void _startTimeAPMInvalidGwkTest();
    void _startTimePX4FromSensorGpsTest();
    void _startTimePX4FromVehicleGnssTest();
    void _startTimePX4ZeroUtcTest();
    void _startTimeClearedOnResetTest();
    void _parseProgressULogTest();
    void _parseProgressDataFlashTest();
    void _startParsingAsyncProgressTest();
    void _clearDuringAsyncParseTest();
};
