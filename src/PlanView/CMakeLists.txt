# ============================================================================
# Plan View Module
# Mission planning view, editors, and map visuals
# ============================================================================

qt_add_library(PlanViewModule STATIC)

set_source_files_properties(
    PlanEditLayers.qml
    PROPERTIES
        QT_QML_SINGLETON_TYPE TRUE
)

qgc_add_qml_module(
    PlanViewModule
    URI QGroundControl.PlanView
    VERSION 1.0
    RESOURCE_PREFIX /qml
    QML_FILES
        CameraCalcCamera.qml
        CameraCalcGrid.qml
        CameraSection.qml
        CorridorScanEditor.qml
        FenceTabPage.qml
        FenceInspector.qml
        FenceItemList.qml
        FWLandingPatternEditor.qml
        LandingPatternCameraSection.qml
        MissionDefaultsEditor.qml
        MissionItemEditorLoader.qml
        MissionItemIndexLabel.qml
        MissionItemInspector.qml
        MissionItemList.qml
        MissionItemMenu.qml
        MissionItemRow.qml
        MissionSettingsEditor.qml
        MissionSightPanel.qml
        MissionStats.qml
        MissionTabPage.qml
        PlanEditLayers.qml
        PlanInspectorHeader.qml
        PlanListInspector.qml
        PlanPanel.qml
        PlanPanelGroupHeader.qml
        PlanPanelIconButton.qml
        PlanPanelLogic.js
        PlanPanelRow.qml
        PlanPanelTabBar.qml
        PlanTabPage.qml
        PlanToolBarIndicators.qml
        PlanView.qml
        PlanViewRightPanel.qml
        PlanViewGeoMap.qml
        RallyPointAltitudeEditor.qml
        RallyPointList.qml
        RallyPointInspector.qml
        RallyTabPage.qml
        SimpleItemEditor.qml
        StructureScanEditor.qml
        SurveyItemEditor.qml
        TerrainStatus.qml
        TerrainStatusHeadline.qml
        TerrainStatusLogic.js
        TerrainStatusWaypointRow.qml
        TransectStyleComplexItemEditor.qml
        TransectStyleComplexItemStats.qml
        TransectStyleComplexItemTerrainFollow.qml
        TransformEditor.qml
        VTOLLandingPatternEditor.qml
    NO_PLUGIN
)

# Files whose runtime alias differs from their on-disk filename.
set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/resources/AdvancedSliders.svg"
    PROPERTIES
        QT_RESOURCE_ALIAS "PlanSimpleItemAdvanced.svg"
)
set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/resources/gear-black.svg"
    PROPERTIES
        QT_RESOURCE_ALIAS "PlanSimpleItemBasic.svg"
)
set_source_files_properties(
    "${CMAKE_SOURCE_DIR}/resources/camera.svg"
    PROPERTIES
        QT_RESOURCE_ALIAS "PlanSimpleItemCamera.svg"
)

qt_add_resources(
    PlanViewModule planview_resources
    PREFIX "/res"
    BASE "${CMAKE_SOURCE_DIR}/resources"
    FILES
        "${CMAKE_SOURCE_DIR}/resources/AdvancedSliders.svg"
        "${CMAKE_SOURCE_DIR}/resources/camera.svg"
        "${CMAKE_SOURCE_DIR}/resources/chevron-double-left.svg"
        "${CMAKE_SOURCE_DIR}/resources/DropArrow.svg"
        "${CMAKE_SOURCE_DIR}/resources/gear-black.svg"
        "${CMAKE_SOURCE_DIR}/resources/line-of-sight.svg"
        "${CMAKE_SOURCE_DIR}/resources/RallyPoint.svg"
        "${CMAKE_SOURCE_DIR}/resources/sliders.svg"
        "${CMAKE_SOURCE_DIR}/resources/SaveToDisk.svg"
        "${CMAKE_SOURCE_DIR}/resources/terrain.svg"
        "${CMAKE_SOURCE_DIR}/resources/UploadToVehicle.svg"
        "${CMAKE_SOURCE_DIR}/resources/waypoint.svg"
)

qt_add_resources(
    PlanViewModule planview_qmlimages
    PREFIX "/qmlimages"
    BASE "${CMAKE_SOURCE_DIR}/resources"
    FILES
        "${CMAKE_SOURCE_DIR}/resources/PatternCamera.png"
        "${CMAKE_SOURCE_DIR}/resources/PatternGrid.png"
        "${CMAKE_SOURCE_DIR}/resources/PatternPresets.png"
        "${CMAKE_SOURCE_DIR}/resources/PatternTerrain.png"
)

qgc_configure_local_targets()
