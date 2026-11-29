# QGroundControl 설정 문제 해결

호스트 컴퓨터에서 _QGroundContro&#x6C;_&#xC758; 설정 및 설치와 관련된 문제 해결 방법을 설명합니다.

:::tip
_QGroundContro&#x6C;_&#xC744; **사용**하여 기체 연동시 발생하는 문제는 [QGroundControl 기체 연동 문제](../troubleshooting/qgc_usage.md)에서 설명합니다.
:::

## Windows: UI 렌더링/비디오 드라이버 문제 {#opengl_troubleshooting}

Windows에서 UI 렌더링 문제 또는 비디오 드라이버 충돌이 발생하는 경우에는 "비정상적" OpenGL 드라이버가 원인일 수 있습니다. _QGroundContro&#x6C;_&#xC740; "안전한" 동영상 모드에서 _QGroundContro&#x6C;_&#xC744; 시작하는 데 사용할 수 있는 3가지 단축키를 제공합니다(순서대로 시도).

- **QGroundControl:** QGroundControl은 OpenGL 그래픽 드라이버를 직접 사용합니다.
- **GPU 호환성 모드:** QGC는 DirectX 위에 OpenGL을 구현하는 ANGLE 드라이버를 사용합니다.
- **GPU Safe Mode:** QGC uses a software rasterizer for the UI (this is very slow).
  Video is decoded in software too, unless a hardware decoder is selected in the video settings.

## Windows: WiFi 기체 연결 불량 {#waiting_for_connection}

Wi-Fi를 통해 기체 연결시 _QGroundContro&#x6C;_&#xC774; 영구적으로 유지되는 경우(예: _기체 연결 대기_), 가능한 원인은 IP 트래픽이 방화벽 소프트웨어에 의해 차단되기 때문일 수 있습니다.

해결책은 방화벽을 통해 _QGroundControl_ 앱을 허용하는 것입니다.

:::info
연결을 허용하기 위해 네트워크 프로필을 공개에서 비공개로 간단히 전환할 수 있지만, PC가 네트워크에 노출되므로 주의하십시오.
:::

_Windows Defende&#x72;_&#xB97C; 사용하는 경우:

- **시작** 표시줄에서 다음을 입력/선택합니다.
- 스크롤하여 _방화벽을 통해 앱 허용_ 옵션을 선택합니다.
- _QGroundContro&#x6C;_&#xC744; 선택하고 _액세스_ 선택기를 **허용**으로 변경합니다.

  **Tip** 프로그램은 파일 이름이 아닌 설명의 알파벳 순서로 나열됩니다.
  _QGroundControl 개발 팀에서 제공하는 오픈 소스 지상 관제 앱_

## Video Does Not Show {#video_troubleshooting}

The [Video indicator](../fly_view/fly_view_toolbar.md#video) in the Fly View toolbar tells whether a stream arrives:
its dropdown shows the bitrate, decoder, display path and packet loss of each stream
(see [Video Statistics](../fly_view/video.md#video-statistics)).

- **Nothing arrives** (the view says **WAITING FOR VIDEO**, and the dropdown shows no frame rate): check the
  **Source** and its address in [Application Settings > Video](../settings_view/video.md), that no other program
  listens on the same UDP port, and that no firewall blocks the stream (on Windows, allow _QGroundControl_ through the
  firewall as described [above](#waiting_for_connection)). To receive an RTSP stream over TCP, enter its address as
  `rtspt://`.
- **The stream arrives but has no picture**: _QGroundControl_ says in a message why it can't decode the stream. When
  the dropdown names a hardware **Decoder**, set **Force video decoder priority** to **Software**.
- **The picture is wrong** (wrong colours, or a green or torn picture): turn on **Force CPU video path**. If that
  doesn't help, set **Force video decoder priority** to **Software**.
- **_QGroundControl_ says at startup that GStreamer failed to initialize**: it plays the streams with Qt Multimedia
  instead, which the **Video backend** setting can also choose. The application log has the cause.

These settings are described in [Application Settings > Video](../settings_view/video.md#settings). When you report a
video problem, attach the [application log](console_logging.md), with the logging categories
`Video.GStreamer.GstVideoReceiver` and `Video.VideoManager` turned on.

When a stream played with GStreamer fails or stalls, _QGroundControl_ also saves a graph of its video pipeline as a
`.dot` file in the `qgc-pipeline-dot` folder of its cache directory (on Linux, under `~/.cache/QGroundControl/`). It
keeps the 10 newest files, and the log names each file it saves. Attach the newest one as well: it shows the pipeline's
elements and formats but not their settings, so it holds no stream address or password.
