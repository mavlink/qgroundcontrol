#pragma once

#include "UnitTest.h"

/// What a recorder's reports, the end of a session and the time do to a recording, without a stream.
class RecordingControllerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testRecordsUntilEnded();
    void _testMovesOnToNextPart();
    void _testFollowsRecorderReports();
    void _testIgnoresReportsOnOtherFiles();
};
