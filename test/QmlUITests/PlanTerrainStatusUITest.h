#pragma once

#include <QtCore/QStringList>

#include "PlanPanelUITestBase.h"
#include "TerrainClearance.h"

class QGeoCoordinate;
class TerrainProfile;

/// UI test for the terrain panel of the Plan View, and what the map shows of it. Tests are offline.
class PlanTerrainStatusUITest : public PlanPanelUITestBase
{
    Q_OBJECT

public:
    PlanTerrainStatusUITest() = default;

private slots:
    void _headlineStepsThroughThePlaces();
    void _openedSurveyIsInView_data();
    void _openedSurveyIsInView();
    void _mapIsColoredWhereThePlacesAre_data();
    void _mapIsColoredWhereThePlacesAre();
    void _flyViewChecksTheSameLegs_data();
    void _flyViewChecksTheSameLegs();
    void _editsAreFollowed();
    void _sightKeepsTheTerrainWarningInBothViews();
    void _roverHasNoClearance();
    void _unitsAreFollowed();
    void _missingTerrainIsNeverClear();
    void _patternAreaKeepsItsColor_data();
    void _patternAreaKeepsItsColor();
    void _glideSlopeKeepsItsColor();
    void _closedPanelWarns();
    void _waypointRowSelects();
    void _zoomedChartFollowsTheSelection();
    void _dragScrollsTheZoomedChart();
    void _cursorFollowsTheMouse();
    void _clickOnTheChartSelects();
    void _resizeLeavesTheMapAlone();
    void _touchesLeaveTheMapAlone();

private:
    /// A level mission over the hill of the test terrain: waypoints 1 to 4, which hits the hill between 2 and 3
    void _loadHillMission();
    /// Opens test/plans/Monument-Valley-<name>.plan as the user does, and waits for its terrain
    void _openMonumentValleyPlan(const QString& name);
    TerrainProfile* _profile();
    /// The kinds of the parts which the headline shows
    QStringList _headlineKinds();
    QString _headlineText(const QString& kind);
    /// The parts of the path drawn in the color of the level, as the two ends of each
    QList<QPair<QGeoCoordinate, QGeoCoordinate>> _coloredSegments(TerrainClearance::Level level);
    QGeoCoordinate _cursorOnMap();
};
