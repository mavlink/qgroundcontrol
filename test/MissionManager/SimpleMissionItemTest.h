#pragma once

#include <memory>

#include "MultiSignalSpy.h"
#include "QGCMAVLinkTypes.h"
#include "QGroundControlQmlGlobal.h"
#include "VisualMissionItemTest.h"

class SimpleMissionItem;

/// Unit test for SimpleMissionItem

class SimpleMissionItemTest : public VisualMissionItemTest
{
    Q_OBJECT

public:
    void init() override;
    void cleanup() override;

private slots:
    void _testSignals();
    void _testEditorFacts();
    void _testDefaultValues();
    void _testCommandChangeCoordinateCarryOver_data();
    void _testCommandChangeCoordinateCarryOver();
    void _additionalTimeDelayIsHoldTime_data();
    void _additionalTimeDelayIsHoldTime();
    void _loiterRadiusShownWhenEditable_data();
    void _loiterRadiusShownWhenEditable();
    void _testCameraSectionDirty();
    void _testSpeedSectionDirty();
    void _testCameraSection();
    void _testSpeedSection();
    void _testAltitudePropogation();
    void _testCalcAboveTerrainSaveLoad();
    void _testTerrainDependentLoadQueriesTerrain_data();
    void _testTerrainDependentLoadQueriesTerrain();
    void _testFlyViewTerrainQuery();

private:
    void _testEditorFactsWorker(QGCMAVLinkTypes::VehicleClass_t vehicleClass, QGCMAVLinkTypes::VehicleClass_t vtolMode);
    bool _classMatch(QGCMAVLinkTypes::VehicleClass_t vehicleClass, QGCMAVLinkTypes::VehicleClass_t testClass);

    SimpleMissionItem* _simpleItem = nullptr;
    std::unique_ptr<MultiSignalSpy> _spySimpleItem;
    std::unique_ptr<MultiSignalSpy> _spyVisualItem;
};
