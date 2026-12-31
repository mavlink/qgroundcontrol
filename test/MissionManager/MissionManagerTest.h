#pragma once

#include "MissionControllerManagerTest.h"
#include "MockLinkMissionItemHandler.h"

class MissionManagerTest : public MissionControllerManagerTest
{
    Q_OBJECT

private slots:
    void init() override;
    void _currentMissionItem_data();
    void _currentMissionItem();
    void _testWriteFailureHandlingPX4();
    void _testWriteFailureHandlingAPM();
    void _testReadFailureHandlingPX4();
    void _testReadFailureHandlingAPM();
    void _testErrorAckFailureStrings();
    void _testArduPilotGuidedGoto();
    void _testGuidedItemRejected();
    void _testDoSetActuatorParam5And6();

private:
    void _roundTripItems(MockLinkMissionItemHandler::FailureMode_t failureMode, MAV_MISSION_RESULT failureAckResult, bool shouldFail);
    void _writeItems(MockLinkMissionItemHandler::FailureMode_t failureMode, MAV_MISSION_RESULT failureAckResult, bool shouldFail, int expectedErrorCode = -1);
    void _testWriteFailureHandlingWorker();
    void _testReadFailureHandlingWorker();

    static const TestCase_t _rgTestCases[];
    static const size_t _cTestCases;
};
