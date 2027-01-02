#pragma once

#include "SettingsGroup.h"

class PlanViewSettings : public SettingsGroup
{
    Q_OBJECT

public:
    PlanViewSettings(QObject* parent = nullptr);
    DEFINE_SETTING_NAME_GROUP()

    // Most individual settings related to PlanView are still in AppSettings due to historical reasons.

    DEFINE_SETTINGFACT(displayPresetsTabFirst)
    DEFINE_SETTINGFACT(showMissionItemStatus)
    DEFINE_SETTINGFACT(useConditionGate)
    DEFINE_SETTINGFACT(takeoffItemNotRequired)
    DEFINE_SETTINGFACT(allowMultipleLandingPatterns)
    DEFINE_SETTINGFACT(showGimbalOnlyWhenSet)
    DEFINE_SETTINGFACT(vtolTransitionDistance)
    DEFINE_SETTINGFACT(sightObserverHeight)
    DEFINE_SETTINGFACT(sightUseObstacles)
    DEFINE_SETTINGFACT(sightObstacleFolder)
    DEFINE_SETTINGFACT(geoMapCameraMode)
    DEFINE_SETTINGFACT(geoMapCameraTilt)
    DEFINE_SETTINGFACT(minimumTerrainClearance)
    DEFINE_SETTINGFACT(terrainStatusShowProfile)
    DEFINE_SETTINGFACT(terrainStatusHeight)
};
