#pragma once

#include "PortableTest.h"

class ScheduledTaskTest : public PortableTest
{
    Q_OBJECT

private slots:
    void _replacementAndReentrantScheduling();
    void _switchClocks();
    void _advanceToNextLiveDeadline();
    void _repeatingRunsUntilCancelled();
    void _dependencyLifetime_data();
    void _dependencyLifetime();
    void _cancellationAndReplacement_data();
    void _cancellationAndReplacement();
    void _invalidRequests_data();
    void _invalidRequests();
    void _callbackDestroysDependency_data();
    void _callbackDestroysDependency();
};
