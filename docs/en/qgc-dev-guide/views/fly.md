# Fly View

- Top level QML code is in **FlightDisplayView.qml**
- QML code communicates with `MissionController` (C++) for mission display
- Instrument widgets communicate with active Vehicle object
- Two main inner views are:
  - `FlightDisplayViewMap`
  - `FlyViewVideo`, around the `VideoView` of the `QGroundControl.VideoManager` QML module (`src/VideoManager/Qml`),
    which has the video in the main view. It takes the presses on the video: a double-click toggles full screen, and the
    clicks and drags it reports go to the gimbal and camera tracking controllers of `FlyViewVideo`. Two fingers or the mouse wheel on the video zoom the camera (`CameraPinchZoom`).
- `FlyViewTiles` decides which of the two has the main view. It shows the map and the other video sources (`VideoTile`) in
  a strip of tiles or in windows of their own.
