# Fly View

:::tip Having trouble?
For connection issues, see [Connection Problems](../troubleshooting/vehicle_connection.md). For mission resume issues during flight, see [Resume Mission Failures](../troubleshooting/resume_mission.md).
:::

The Fly View is used to command and monitor the vehicle.

## Overview

<img src="../../../assets/fly/fly_view_overview.svg" alt="Fly View overview" style="height: 30em; vertical-align: text-bottom;" />

- **View Selector:** Allows you to switch between the main views (Fly, Plan, Analyze, Vehicle Configuration, Application Settings).
- **[Status Indicators](fly_view_toolbar.md):** Shows flight status and mode as well as the status of the main components of the vehicle.
- **[Actions](fly_tools.md):** Allows you to command the vehicle to take a specific action.
- **[Camera Tools](camera_tools.md):** Switch between still and video modes, start/stop capture, and control camera settings.
- **[Video](video.md):** Display the video from the vehicle. Allows you to toggle between video or map as the main display.
- **[Telemetry Values](instrument_panel.md):** Displays configurable telemetry values.
- **[Attitude/Compass](hud.md):** Provides virtual horizon and heading information.
- **Map:** Displays the positions of all connected vehicles and the mission for the current vehicle. Can be switched between multiple variations.
  - You can drag the map to move it around (the map automatically re-centres on the vehicle after a certain amount of time).
  - You can zoom the map in and out using the zoom buttons, mouse wheel, track pad or pinch on a tablet.
  - Once flying, you can click on the map to set a [Go to](#map_actions) or [Orbit at](#map_actions) location.

There are a number of other elements that are not displayed by default and are only displayed in certain conditions or for certain vehicle types.

## 액션/태스크

다음 섹션에서는 비행 화면에서 일반적인 작업 수행 방법을 설명합니다.

:::info
Many of the available options depend on both the vehicle type and its current state.
:::

### Actions associated with a map position {#map_actions}

There are a number of actions which can be taken which are associated with a specific position on the map. To use these actions:

1. Click on the map at a specific position
2. A popup will display showing you the list of available actions
3. Select the action you want
4. Confirm the action

Examples of map position actions are Go To Location, Orbit and so forth.

### 일시 중지

이륙, 착륙, RTL, 임무 실행 및 위치 궤도를 포함한 대부분의 작업을 일시 중지할 수 있습니다. 일시 정지 시 기체의 동작은 기체 유형에 따라 달라집니다. 일반적으로 멀티콥터는 호버링을 하고, 고정익은 선회 비행을합니다.

:::info
_위치 이동_ 작업은 일시 중지가 불가능 합니다.
:::

일시 중지하려면:

1. _비행 도&#xAD6C;_&#xC5D0;서 **일시중지** 버튼을 클릭합니다.
2. 선택적으로 오른쪽 수직 슬라이더를 사용하여 새 고도를 설정합니다.
3. [Confirm](fly_tools.md#confirmation) the action.

### 미션

#### 미션 시작 {#start_mission}

You can start a mission when the vehicle is landed (the start mission confirmation button is often displayed by default).

착륙후 임무를 시작하려면:

1. _비행 도&#xAD6C;_&#xC5D0;서 **액션** 버튼을 클릭합니다.

2. 대화 상자에서 _미션 시작_ 작업을 선택합니다.

3. [Confirm](fly_tools.md#confirmation) the action to start the mission.

#### 미션 지속 {#continue_mission}

You can _continue_ mission from the _next_ waypoint when you're flying (the _Continue Mission_ confirmation button is often displayed by default after you takeoff).

:::info
미션 지속과 [미션 재개](#resume_mission)는 차이가 있습니다.
지속은 일시 중지되었거나 이륙했기 때문에, 이륙 미션 명령을 놓친 미션를 다시 시작시에 사용합니다.
미션 재개는 착륙지 복귀를 사용하였거나 미션 중간 착륙시 사용합니다(예: 배터리 교체). 그런 다음 다음 미션 항목을 지속할 수 있습니다(즉, 미션에서 지속하는 것이 아니라 미션에 있었던 위치로 이동합니다).
:::

현재 임무를 계속할 수 있습니다(이미 임무에 참여하지 않는 한!):

1. _비행 도&#xAD6C;_&#xC5D0;서 **액션** 버튼을 클릭합니다.

2. 대화 상자에서 _임무 지속_ 작업을 선택합니다.

3. [Confirm](fly_tools.md#confirmation) the action to continue the mission.

#### 임무 재개 {#resume_mission}

_Resume Mission_ is used to resume a mission after performing an [RTL/Return](hud.md#rtl) or [Land](hud.md#land) from within a mission (in order, for example, to perform a battery change).

:::info
배터리를 교체하는 경우에는 배터리를 분리한 후 기체에서 QGroundControl를 분리하지 **마십시오**.
새 배터리를 교체하면 _QGroundContro&#x6C;_&#xC5D0;서 차량을 다시 감지하고 자동으로 연결을 복원합니다.
:::

착륙 후에는 _비행 계획 완료_ 대화상자가 표시되며, 이 대화상자에서는 계획을 기체에서 제거하거나, 기체에 그대로 두거나, 또는 통과한 마지막 웨이포인트에서 임무를 재개합니다.

임무 재개를 선택하면 _QGroundContro&#x6C;_&#xC5D0;서 임무를 재구성하고 차량에 업로드합니다.
Then [confirm](fly_tools.md#confirmation) the action to continue the mission.

:::info
임무는 임무의 다음 단계에 영향을 미치는 마지막 웨이포인트에 여러 항목이 있을 수 있으므로, 기체가 실행한 마지막 미션 항목에서 단순히 재개할 수 없습니다(예: 속도 명령 또는 카메라 제어 명령).
대신 _QGroundContro&#x6C;_&#xC740; 비행한 마지막 임무 항목부터 시작하여 임무를 재구성하고 자동으로 임무 앞에 관련 명령을 추가합니다.
:::

#### 착륙 후 임무 프롬프트 제거 {#resume_mission_prompt}

임무가 완료후 기체가 착륙한 다음 시동이 해제되면 기체의 임무를 제거하라는 메시지가 표시됩니다.
이는 이전의 임무가 의도치 않게 기체에 저장되어, 예기치 않은 동작을 초래하는 문제를 방지합니다.

### 비디오 출력 {#video_switcher}

비디오 스트리밍이 활성화되면, _QGroundContro&#x6C;_&#xC740; 지도 왼쪽 하단의 "비디오 전환기 창"에 현재 선택된 기체의 비디오 스트림을 표시합니다.
You can press the switcher anywhere to toggle _Video_ and _Map_ to foreground.

:::info
Video streaming is configured/enabled in [Application Settings > Video](../settings_view/video.md).
:::

스위처의 컨트롤을 사용하여, 비디오 디스플레이를 추가로 설정할 수 있습니다.

- 오른쪽 상단 모서리에 있는 아이콘을 끌어 스위처의 크기를 조정합니다.
- 왼쪽 하단의 토글 아이콘을 눌러 스위처를 숨깁니다.
- 왼쪽 상단 모서리에 있는 아이콘을 눌러서 비디오 스위처 창을 분리합니다.
  분리된 창을 닫으면 스위처가 QGroundControl의 비행 화면으로 다시 전환됩니다.

### 동영상 녹화

카메라와 기체에서 지원하는 경우 _QGroundContro&#x6C;_&#xC5D0;서 카메라 자체의 동영상 녹화를 시작하거나 중지할 수 있습니다. _QGroundContro&#x6C;_&#xC740; 또한 비디오 스트림을 녹화하고 로컬에 저장할 수 있습니다.

:::tip
카메라에 저장된 동영상의 품질은 훨씬 높을 수 있지만, 지상국의 녹화 용량은 훨씬 더 클 수 있습니다.
:::

#### 비디오 스트림 녹화(GCS에서)

Video stream recording is controlled on the [video stream instrument page](camera_tools.md#video_instrument_page).
새 비디오 녹화를 시작하려면, 빨간색 원을 누르십시오(원을 누를 때마다 새 비디오 파일이 생성됨).

Video stream recording is configured in the Application Settings:

- [Video > Local Video Storage](../settings_view/video.md#local-video-storage) - the recording file format (MP4 by
  default; MOV and Matroska can be chosen instead) and the storage limits.
- [General > Application Load/Save Path](../settings_view/general.md#load_save_path) - recordings are saved in its
  `Video` folder.

:::tip
저장된 동영상에는 동영상 스트림 자체만 포함됩니다.
QGroundControl 애플리케이션을 포함하여 비디오를 녹화하려면 별도의 화면 녹화 프로그램을 사용하여야 합니다.
:::

#### 카메라 비디오 녹화

Start/stop video recording _on the camera itself_ using the [camera tools](camera_tools.md).
먼저 비디오 모드로 전환한 다음, 빨간색 버튼을 클릭하여 녹화를 시작합니다.
