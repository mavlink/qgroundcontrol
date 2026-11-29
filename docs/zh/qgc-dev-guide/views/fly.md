# 飞视图

- 顶级QML代码在FlightDisplayView.qml中
- QML代码与MissionController（C ++）通信以进行任务显示
- 仪器小部件与活动的Vehicle对象通信
- 两个主要的内部view是：
  - `FlightDisplayViewMap`
  - `FlyViewVideo`, around the `VideoView` of the `QGroundControl.VideoManager` QML module (`src/VideoManager/Qml`),
    which shows the other video sources in tiles (`VideoTiles`) while the video is the main view. There it also takes
    the presses on the video: a double-click toggles full screen, and the clicks and drags it reports go to the gimbal
    and camera tracking controllers of `FlyViewVideo`. Two fingers on the video zoom the camera (`CameraPinchZoom`).
