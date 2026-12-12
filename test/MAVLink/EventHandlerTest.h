#pragma once

#include "UnitTest.h"

/// Unit tests for EventHandler::setMetadata(): loads that fail, and events queued until a load.
class EventHandlerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testSetMetadataDropsFailedLoad_data();
    void _testSetMetadataDropsFailedLoad();
    void _testSetMetadataDeliversQueuedEvents_data();
    void _testSetMetadataDeliversQueuedEvents();
};
