#pragma once

#include <memory>

#include "BaseClasses/MissionTest.h"
#include "MultiSignalSpy.h"

class StructureScanComplexItem;

class StructureScanComplexItemTest : public OfflineMissionTest
{
    Q_OBJECT

public:
    StructureScanComplexItemTest();

protected:
    void init() final;
    void cleanup() final;

private slots:
    void _testDirty();
    void _testSaveLoad();
    void _testItemCount();
    void _testLargeStandoffFlightPolygon();
    void _boundingCubeHoldsFlightPolygon_data();
    void _boundingCubeHoldsFlightPolygon();
    void _testAcuteStructureCorner();
    void _testFlightPolygonOffsetFailure();
    void _testSquareOnCameraWithoutWPNextOffset();

private:
    void _initItem();
    void _validateItem(StructureScanComplexItem* item);

    std::unique_ptr<MultiSignalSpy> _multiSpy;
    StructureScanComplexItem* _structureScanItem = nullptr;
    QList<QGeoCoordinate> _polyPoints;
};
