#pragma once

#include "UnitTest.h"

/// Tests for QGCFileWriter (file writes on a worker thread)
class QGCFileWriterTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testFlushWaitsForEverythingQueued();
    void _testFlushEndsWhenTheFileCannotBeOpened();
};
