# Video

When video streaming is enabled (Application Settings - Video), _QGroundControl_ shows the video of the currently selected vehicle in the Fly View, in the main view or in a [tile](#video-tiles) in its bottom left corner.
Tap the tile of the video or the map to show it in the main view.

::: info
Video streaming is configured/enabled in [Application Settings > Video](../settings_view/video.md).
:::

## Full Screen

Press the arrow tab on the right edge of the tool strip to hide everything over the video or the map: the toolbar, the
tool strip, the tiles and all other tools and controls. The tab moves to the left edge of the window. Press it again to
bring everything back. While the video is in the foreground, double-clicking it does the same.

In full screen, the tab at the right edge of the window shows the [camera strip](camera_tools.md#camera-strip) and the
photo and video controls, for instance to take a photo or to track a target. They are hidden again each time you enter full
screen. While you choose a target, and when it is lost, the strip says so even if it is hidden.

Critical messages from the vehicle are still shown. _QGroundControl_ leaves full screen on its own when the connection
to the vehicle is lost, when the video in the foreground is no longer available, or when you choose an action that you have
to confirm, such as on the map. Entering full screen cancels such an action. Prompts that _QGroundControl_ shows by itself,
such as to start the mission or to abort a landing, wait until you leave full screen.

::: warning
The virtual joysticks are hidden as well: don't use full screen while you fly with them.
:::

## Compass Strip

While the video is in the foreground, also in full screen, the compass strip at the top of the picture shows where the
vehicle is heading, with the heading in degrees in the middle. It marks:

- **Home** (house) - with the distance to it.
- **Next waypoint** (orange diamond) - during a mission.
- **Direction of travel** (green arrow) - while the vehicle moves. Beside the middle, it shows how the vehicle drifts.
- **Camera** (camera icon) - where the gimbal points the camera, unless that is about straight ahead.

What is beyond an end of the strip is marked at that end, with an arrow for the way to turn, except for the direction of
travel. To hide the strip, turn off **Compass Strip** under **Video Display** in the **Video** tab of the
[camera panel](camera_tools.md).

## Camera Zoom

When the vehicle's camera can zoom and the video is in the foreground, spread two fingers on the video to zoom in, or
pinch them to zoom out. The further you move them, the more steps the camera zooms. The mouse wheel zooms too:
turn it up over the video to zoom in one step per notch, or down to zoom out. A joystick button can be set to zoom as
well.

The camera strip shows the camera's zoom level. While the multi-vehicle panel is shown, the level is hidden, but
pinching and the mouse wheel still work.

## When There Is No Picture

When a stream is lost, its last picture stays on screen, dimmed, under **VIDEO LOST - RECONNECTING** until the video
returns. A stream you stop or change is cleared instead.

When no new picture has arrived for 2 seconds, the last one is dimmed under **VIDEO FROZEN**, in full screen too: don't
steer by it. The video goes on with the next picture, or counts as lost if none arrives.

A video view without a picture says why: **WAITING FOR VIDEO** until the stream arrives, **VIDEO DISABLED WHILE
DISARMED** while [Disable Video Stream When Disarmed](../settings_view/video.md#settings) keeps it off for a disarmed
vehicle, and **VIDEO STOPPED** once the video was stopped.

If a video decoder or a recording stops responding, _QGroundControl_ tells you after about a minute, and a picture
that froze is taken off the screen. That video works again only once _QGroundControl_ is restarted.

When a stream arrives but can't be decoded, as on a ground station that has no decoder for its codec, _QGroundControl_
says why, once. The stream is still received and [can be recorded](#record-video-stream-on-gcs), and its picture
appears as soon as a decoder works: one is tried again after a second, and then at intervals that grow to 30 seconds.

On Android and iOS the video is not decoded while _QGroundControl_ is in the background, which saves battery. Back in
the app, the view says **WAITING FOR VIDEO** until the stream's next keyframe arrives. A recording goes on for as long
as the stream arrives.

On Android, _QGroundControl_ shows a notification while a vehicle is connected or a video is being recorded. With it,
Android keeps the app's network open in the background, where it would otherwise cut it after a few seconds: the stream
stays connected and a recording goes on in the same file. Tap the notification to return to the app. Android 13 and
later ask once whether _QGroundControl_ may show notifications; the stream and the recording go on in the background
without it too. Telemetry is not handled while the app is in the background: the vehicle's messages are handled when
the app returns, and a recording's telemetry subtitles have a gap for that time.

## Tiles {#video-tiles}

The Fly View shows either the map or a video in its main view, and everything else in a strip of small tiles in the
bottom left corner. Full screen hides the strip. Each tile has a name:

1. The map.
1. The main video, while the map has the main view.
1. The USB camera chosen as **USB Camera Tile** in [Application Settings > Video](../settings_view/video.md#video-source),
   while the video source is a stream.
1. The other video streams of the vehicle's current camera, such as its thermal stream, if **Show All Streams of Each
   Camera** is on.
1. The current video streams of the vehicle's other MAVLink cameras, in the order the camera tools list the cameras, if
   **Show All Cameras** is on. If both settings are on, all of those cameras' streams.

Both settings are in [Application Settings > Video](../settings_view/video.md#video-tiles). By default
**Show All Cameras** is on and **Show All Streams of Each Camera** is off.

There is no limit to the number of tiles. A camera that advertises several streams at one address (the same URL or UDP
port) sends one of them at a time, so only one of those streams gets a tile. A stream of a type _QGroundControl_ can't
play, such as raw thermal data, isn't offered.

Without any video the map has the main view and there are no tiles.

The strip has these controls. On a computer, the icons appear when the mouse is over the tiles:

- **Scroll**: where the tiles don't fit, drag the strip sideways, or turn the mouse wheel over a video tile. Over the
  map's tile the mouse wheel zooms the map.
- **Resize**: drag the icon in the top right corner of the strip up or down. All tiles have the same size, which is
  saved.
- **Hide**: press the arrows in the bottom left corner. The arrow button that is left shows the tiles again. This is
  saved as well.
- **Detach** (not on Android and iOS): press the icon in the top left corner of a tile to move it to a window of its
  own, which you can move and resize like any other. Close the window to put the tile back in the strip. It also goes
  back when what it shows takes the main view.

Tap the map's tile to show the map in the main view. Tap a video's tile to show that video
there and make it the main video:

- A camera's stream becomes that camera's current stream, and its camera the current camera, as when you select them in
  the [camera tools](camera_tools.md)' settings. The camera controls, recordings and photos are then
  that camera's and that stream's. The stream that was the main video gets a tile. Both streams keep playing: they
  aren't connected to again.
- The USB camera becomes the main video, and the stream takes the camera's tile. Tap the stream's tile to change them
  back. This choice is saved: the camera is the main video again the next time _QGroundControl_ starts, and each time
  it is plugged back in, until you tap the stream's tile or choose another **USB Camera Tile**. Meanwhile, taps, drags
  and pinches on the video don't move the gimbal or control the vehicle's camera, whose picture it isn't.

A tile says **WAITING FOR VIDEO** until its video arrives and **VIDEO FROZEN** or **VIDEO LOST - RECONNECTING** over a
picture that isn't live, as the main view does.

The vehicle is asked to send the stream of every tile, also while the map has the main view, so each takes some of the
link's bandwidth. Only tiles that are scrolled into view take a video decoder on the ground station as well; one that
comes into view shows its picture from the stream's next keyframe on. To save bandwidth, hide the tiles: after 15 seconds
all streams but the main video's are disconnected, unless one of them is in a window of its own. They connect again once
the tiles are shown. A USB camera in a tile is turned off and on the same way.

Recordings are of the main video and of the tiles that show the same camera's other streams, whether they are scrolled
into view or not. Photos leave out the tiles that aren't in view. Each is in a file of its own with the stream's name added
(for example `2026-10-24_10.15.00.Thermal-2.mp4`). Other cameras' tiles aren't recorded. A stream that is being recorded
goes on being recorded until you stop the recording, also when it changes places with a tile or the tiles are hidden.

## Video Statistics

While a video stream plays, the [camera strip](camera_tools.md#camera-strip) in the top right corner of the Fly View shows its frame
rate. It turns orange while a stream loses packets, drops frames, or shows less than three quarters of the frame rate its
camera advertises. To check the health of the video link, click it: the **Video** tab of the
[camera panel](camera_tools.md) shows, about once a second:

- **Source** and **URL**: how the stream arrives (RTSP, RTP/UDP, MPEG-TS over UDP or TCP) and its address, without
  user name, password or query values.
- **Camera stream**: the name of the stream a MAVLink camera advertises.
- **Frame rate**: frames shown per second, averaged over the last three seconds.
- **Dropped**: frames dropped since the stream started because decoding or display couldn't keep up.
- **Bitrate**: compressed video received, averaged over the last three seconds.
- **Video**: resolution and video format, such as H.264.
- **Keyframe interval**: the time between the last two keyframes. A long interval makes the picture take longer to
  recover from packet loss.
- **Decoder**: the video decoder, and whether it decodes in hardware or software. **Decoder restarts** counts the times
  the decoder was replaced after an error or a stall. A hardware decoder that shows nothing, though the stream gave
  it a keyframe to start from or it had replaced a decoder that failed, is left out from then on, and the next decoder
  takes over. It gets its turn again when the decoder setting changes or QGroundControl restarts.
- **Display path**: how decoded frames reach the screen: `CPU`, or the zero-copy GPU path (for example `DMABuf`, `GL`
  or `D3D11`). **GPU fallbacks** counts frames the GPU path couldn't import, which took the CPU path instead.
- **Latency**: how long a frame takes from its arrival to being handed to the display, measured over the last second:
  mostly the RTP jitter buffer, and the frames the decoder holds back, as with
  [Software decoder threads](../settings_view/video.md#settings) above 1. The delays of the camera, the network and
  the screen come on top, so it isn't the whole delay from the camera to your eyes. Not shown with the Qt Multimedia
  video backend.
- **Packet loss** and **Jitter** (RTP streams only: UDP h.264/h.265 and RTSP): the share of packets lost over the last
  second (with the number lost since the stream started), and the variation in packet arrival times.
  Lost are the packets that never arrived, and those dropped on arrival: too late for the **RTP jitter latency**, or
  because more came at once than it holds, as after a link stalls.
  They are not shown for MPEG-TS streams, nor for RTSP streams with the FFmpeg video backend. A UDP stream's packets
  are counted as they arrive, so one that arrives out of order counts as lost until it arrives; in **Low Latency Mode**
  there is also no jitter buffer to wait for it. The FFmpeg video backend counts one as lost when it stops waiting for
  it, after 20 ms at most in that mode.
- **Late / duplicate packets** (RTP streams only): packets that arrived after their playout time, and packets that
  arrived twice. They are not shown for UDP streams in **Low Latency Mode**, which has no jitter buffer to tell them, nor
  with the FFmpeg video backend.
- **Retransmissions** (RTSP): lost packets QGroundControl asked the camera to send again, and how many arrived in time.
- **Uptime**: how long the stream has played since it last connected. **Reconnects** counts the times it came back
  after a loss.
- **Recording**: while recording, how long and how much has been written.

For a MAVLink camera, its advertised frame rate, bitrate and resolution follow the measured ones in brackets.
The indicator's figures are the main picture's. The statistics of each stream in a [tile](#video-tiles) appear below
those of the main picture, under the stream's name.

For a USB camera, the indicator shows the frame rate and the resolution (for example `1080p`), and its dropdown shows
under **USB Camera**:

- **Camera**: the camera's name.
- **Frame rate**: frames shown per second, averaged over the last three seconds, followed by the frame rate the camera
  was set up for. Many USB cameras lower their frame rate in dim light to expose longer.
- **Video**: resolution and the format the camera sends, such as MJPEG or YUYV.
- **Display path**: `CPU` for frames in memory, `GPU` for frames that reach the screen as textures.
- **Uptime**: how long the camera has shown video.

QGroundControl tells you when the USB camera reports an error, and tries it again a few times, two seconds apart. It
also tells you when the camera is unplugged, and shows its video again once it is plugged back in.

The same tab sets the **Grid Lines**, [Telemetry Overlay](video_overlay.md#live-overlay), [Compass Strip](#compass-strip)
and **Video Scaling** (under **Video Display**).
**Restart Video** reconnects the streams, and **All Video Settings** opens
[Application Settings > Video](../settings_view/video.md).

## Record Video

If supported by the camera and vehicle, _QGroundControl_ can start and stop video recording on the camera itself. _QGroundControl_ can also record the video stream and save it locally.

:::tip
Video stored on the camera may be of much higher quality, but it is likely that your ground station will have a much larger recording capacity.
:::

### Record Video Stream (on GCS)

Video stream recording is controlled with the record button of the [camera controls](camera_tools.md#video_instrument_page).
Press the red circle to start recording a new video (a new video file is created each time the circle is pressed); the circle will change into a red square while recording is in progress.
The file starts with the stream's next keyframe that comes with the stream's parameter sets, as the keyframes of most cameras do.
If the camera sends keyframes but none that a file can start with, QGroundControl reports five seconds later that the recording failed, rather than record nothing.
A recording isn't started while less than 256 MB is free on the storage the recordings are saved to, and one that is running is stopped once the free space falls below that; QGroundControl says so, the files recorded until then are complete, and recording doesn't start again by itself.
With [Auto-Delete Saved Recordings](../settings_view/video.md#local-video-storage) on, the oldest recordings over its limit are deleted first, to make room.
If the storage fills up all the same, as where its free space can't be read, the recording ends and QGroundControl reports that the storage is full; the video stays on display.
If the stream drops out while recording, the recording continues once the stream is back, in a new file named after the first with `_part2`, `_part3` and so on added (for example `2026-10-24_10.15.00_part2.mp4`).
A recording that runs for longer than an hour continues in a new part the same way, without losing a frame between the parts.
An MP4 or MOV part ends sooner when the space the file sets aside for its index is about to run out, which a very high frame rate can cause.
A new part also starts when the camera changes its resolution or encoding profile during a recording, so that each file holds video of one kind.
A stream whose codec the recording format can't hold (MP4 holds neither MJPEG, VP8 nor MPEG-2 video, and MOV no MPEG-2) is recorded as Matroska instead, in files that end in `.mkv`.
With the Qt Multimedia [video backend](../settings_view/video.md#settings) a stream is recorded as a USB camera is (below),
from the video on display: it continues in the same file once the stream is back.
Recordings carry the time they started and, as their comment, the _QGroundControl_ version that recorded them.

A USB camera is recorded the same way, with its telemetry subtitles. QGroundControl encodes it with Qt: as H.264
where the platform's encoder accepts the camera's frames, otherwise with the next codec that does (H.265, AV1, VP9,
MPEG-4 Part 2 or MPEG-2). On Linux, Qt encodes H.264 only on the GPU (VA-API or NVENC), so without one a USB camera
recording is MPEG-4 Part 2. **Recording Codec** in
[Application Settings > Video](../settings_view/video.md#local-video-storage) picks a codec to try first, and
**Recording Quality** how large the file gets; both apply to a stream recorded with the Qt Multimedia video backend as
well. If Qt can't write the recording format's container, another container is used and the file is named for it. A
recording ends when the USB camera, or its format, changes.

Video stream recording is configured in the Application Settings:

- [Video > Local Video Storage](../settings_view/video.md#local-video-storage) - the recording file format (MP4 by
  default; MOV and Matroska can be chosen instead) and the storage limits.
- [General > Application Load/Save Path](../settings_view/general.md#load_save_path) - recordings are saved in its
  `Video` folder.

::: tip
The stored video includes just the video stream itself.
To record video with QGroundControl application elements displayed, you should use separate screen recording software.
:::

### Record Video on Camera

Start/stop video recording _on the camera itself_ using the [camera tools](camera_tools.md).
First toggle to video mode, then select the red button to start recording.
