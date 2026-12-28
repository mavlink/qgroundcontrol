#pragma once

#include "BaseClasses/VehicleTest.h"

class QGCCameraManagerTest : public VehicleTest
{
    Q_OBJECT

private slots:
    void _testCameraList();
    void _testLostCameraCleanupWithPendingRequest();
    void _testLostCurrentCameraIsAnnounced();
    void _testCamerasOfOneModelAreToldApart();
    void _testStepStreamWithoutCamera();
    void _testStepStreamCyclesSelectableStreams();

private:
    /// A camera appears on the vehicle: one heartbeat, and its answer to the request for its information.
    void _addCamera(uint8_t compId, const char* model);
};
