#pragma once

#include <memory>

#include <QGeoCoordinate>

#include "MultiSignalSpy.h"
#include "TransectStyleComplexItem.h"
#include "TransectStyleComplexItemTestBase.h"

class TestTransectStyleItem;
class PlanMasterController;

class TransectStyleComplexItemTest : public TransectStyleComplexItemTestBase
{
    Q_OBJECT

protected:
    void init() final;
    void cleanup() final;

private slots:
    void _testDirty();
    void _testRebuildTransects();
    void _repeatedUpdatesRebuildFlightPathOnce();
    void _testDistanceSignalling();
    void _testAltitudes();
    void _testStaleTerrainAnswerIsIgnored();
    void _terrainRebuildCancelsOldPath_data();
    void _terrainRebuildCancelsOldPath();
    void _amslAltitudeIsUnknownWithoutTerrainHeights_data();
    void _amslAltitudeIsUnknownWithoutTerrainHeights();
    void _movingHomeKeepsTheAltitudesAboveTerrain();
    void _boundingCubeHoldsTransects_data();
    void _boundingCubeHoldsTransects();

private:
    std::unique_ptr<MultiSignalSpy> _multiSpy;
    TestTransectStyleItem* _transectStyleItem = nullptr;
};

class TestTransectStyleItem : public TransectStyleComplexItem
{
    Q_OBJECT

public:
    TestTransectStyleItem(PlanMasterController* masterController);

    void adjustSurveyAreaPolygon();
    void terrainAnswerArrived(const QList<TerrainPathHeights::Segment>& segmentHeights)
    {
        _polyPathTerrainData(TerrainPathHeights{.status = TerrainStatus::Ok, .segments = segmentHeights});
    }
    void terrainAnswerFailed() { _polyPathTerrainData(TerrainPathHeights{.status = TerrainStatus::Unavailable, .segments = {}}); }
    qsizetype terrainSegmentCount() const { return _rgPathHeightInfo.count(); }

    // Overrides from ComplexMissionItem
    QString patternName() const final { return QString(); }

    bool load(const QJsonObject& complexObject, int sequenceNumber, QString& errorString) final
    {
        Q_UNUSED(complexObject);
        Q_UNUSED(sequenceNumber);
        Q_UNUSED(errorString);
        return false;
    }

    // Overrides from VisualMissionItem
    void save(QJsonArray& missionItems) final { Q_UNUSED(missionItems); }

    bool specifiesCoordinate() const final { return true; }

    double additionalTimeDelay() const final { return 0; }

    bool rebuildTransectsPhase1Called;
    bool recalcComplexDistanceCalled;
    bool recalcCameraShotsCalled;

private slots:
    // Overrides from TransectStyleComplexItem
    void _rebuildTransectsPhase1() final;
    void _recalcCameraShots() final;
};
