#pragma once

#include <QtCore/QVariantMap>
#include <QtPositioning/QGeoCoordinate>

#include "MissionControllerTestBase.h"

class SimpleMissionItem;
class TerrainProfile;

class TerrainProfileTest : public MissionControllerTestBase
{
    Q_OBJECT

private slots:
    void _ridgeBetweenTwoWaypointsIsAHit();
    void _minimumClearanceSettingDecidesWhatIsLow();
    void _descentInPlaceIsFound_data();
    void _descentInPlaceIsFound();
    void _verticalLegsOfAPatternAreMarked();
    void _checksDependOnTheLeg_data();
    void _checksDependOnTheLeg();
    void _returnIsNotCheckedBehindAnUnfinishedSurvey();
    void _surveyLegsAreChecked();
    void _terrainFrameSurveyIsMeasuredFromTheTerrain_data();
    void _terrainFrameSurveyIsMeasuredFromTheTerrain();
    void _terrainFrameSurveyIsReachedOverTheTerrain();
    void _landingPatternIsApproachedInTheAir();
    void _plansOverMonumentValley_data();
    void _plansOverMonumentValley();
    void _surveyHeightChangeIsFollowed();
    void _vehiclesWhichDontFlyHaveNoClearance_data();
    void _vehiclesWhichDontFlyHaveNoClearance();
    void _failedTerrainQueryIsMissingNotLoading();
    void _unknownClearanceIsHatched_data();
    void _unknownClearanceIsHatched();
    void _flyViewHasNoProfile();

private:
    SimpleMissionItem* _addWaypoint(const QGeoCoordinate& coordinate, double altitude, int altitudeFrame);
    /// Opens test/plans/Monument-Valley-<name>.plan and waits for its terrain
    void _openMonumentValleyPlan(const QString& name);
    TerrainProfile* _profile() const;
    bool _waitForProfile(double totalDistance);
};
