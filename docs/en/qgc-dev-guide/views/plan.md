# Plan View

- Top level QML code is in [PlanView.qml](https://github.com/mavlink/qgroundcontrol/blob/master/src/PlanView/PlanView.qml)
- Main visual UI is the map, [PlanViewGeoMap.qml](https://github.com/mavlink/qgroundcontrol/blob/master/src/PlanView/PlanViewGeoMap.qml), built on the GeoMap engine
- The right panel is a tabbed panel with Plan, Mission, Fence and Rally tabs: [PlanPanel.qml](https://github.com/mavlink/qgroundcontrol/blob/master/src/PlanView/PlanPanel.qml).
  The selected tab sets the map editing layer.
- QML communicates with MissionController (C++) which provides the view with the mission item data and methods
- `MissionSight` samples the flight path from `TerrainProfile` and runs the line of sight check in a background job.
  `TerrainSight` reads terrain data and optional [Line of Sight Height Tiles](../file_formats/line_of_sight.md).
  `PlanViewGeoMap.qml` and `TerrainProfileChart` display the result on the map and in the altitude profile.
