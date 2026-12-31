#pragma once

#include <memory>

#include <QtPositioning/QGeoCoordinate>

#include "MultiSignalSpy.h"
#include "TransectStyleComplexItemTestBase.h"

class CorridorScanComplexItem;

class CorridorScanComplexItemTest : public TransectStyleComplexItemTestBase
{
    Q_OBJECT

public:
    CorridorScanComplexItemTest();

protected:
    void init() final;
    void cleanup() final;

private slots:
    void _testDirty();
    void _testSpecifiesCoordinateChanged();
    void _testPathChanges();
    void _testItemGeneration();
    void _testItemCount();
    void _testCameraShots();
    void _testMaxTransectCount();
    void _testClosedAndCrossingCorridors();
    void _testNoTransects();
    void _testEntryPointCameraTriggers();
    void _testZeroWidthCorridor();
    void _testVisualTransectIndices();

private:
    void _waitForReadyForSave();

    std::unique_ptr<MultiSignalSpy> _multiSpyCorridorPolygon;
    CorridorScanComplexItem* _corridorItem = nullptr;
    QList<QGeoCoordinate> _polyLineVertices;

    static constexpr int _expectedTransectCount = 2;
    static constexpr double _corridorLineSegmentDistance = 200.0;
    static constexpr double _corridorWidth = 50.0;
};
