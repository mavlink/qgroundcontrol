# Camera Tools

The camera tools are used to capture still images and video, and to configure the camera.

The camera capture and configuration options depend on the connected camera.

## Camera Strip

The strip in the top right corner, below the toolbar, shows the state of the video, camera and gimbal, each while there is one:

- **FPS** - the video's frame rate. It turns orange while a stream loses packets, drops frames or falls well below the
  camera's frame rate. While no video plays, **Video** shows why instead: **Waiting**, **Reconnecting**, **Stopped** or
  **Disabled while disarmed**.
- **Shutter**, **ISO**, **EV** and **Aperture** - the exposure settings that apply. Under auto exposure these
  show the setting (such as _Auto_), not the values the camera picked.
- **Free** and **Camera Battery** - the camera's storage and battery.
- **Gimbal** - [**Follow Vehicle** or **Hold Heading**](#hold_heading), or **Retracted**. Add the gimbal's angles to the
  [instrument panel](instrument_panel.md) to see them.

Where the window has no room for all of these, the exposure settings are left out first, then the storage and battery,
then the gimbal. The camera panel always has them.

Click a value, or the gear, to open the camera panel.
While the multi-vehicle panel is shown, the strip has only the video and gimbal; use the gear icon of the camera controls in that panel for the rest.
The panel has a tab for each of:

- **Camera** - the camera's own settings, in sections by what they are for, and its storage and battery. The mode is in the camera controls instead, and you [zoom on the video](video.md#camera-zoom).
- **Gimbal** - [gimbal commands and control settings](#gimbal), when the vehicle has a gimbal.
- **Video** - how the video is displayed, and [video statistics](video.md#video-statistics).

Press the arrow tab on the left edge of the photo and video controls to hide these controls and the strip, and again to
show them. _QGroundControl_ remembers this for the next time.

For a camera that can track a target, press the strip's tracking button, then [choose the target](#tracking) on the video.
The configuration for a simple autopilot-connected camera are shown below.

When connected to camera that supports the [MAVLink Camera Protocol](https://mavlink.io/en/services/camera.html) you can additionally configure and use other camera services that it makes available.
For example, if your camera supports video mode you will be able to switch between still image capture and video mode, and start/stop recording.

::: info
Most of the settings that are displayed depend on the camera (they are defined in its [MAVLink Camera Definition File](https://mavlink.io/en/services/camera_def.html)).

> A few common settings are hard-coded: Time Lapse and its Interval under **Photo Capture**, for a camera that captures images itself (shared by all cameras), and Format (storage) and Reset Camera Defaults (sends a reset command to the camera) under **Commands**
> :::

## Gimbal {#gimbal}

The **Gimbal** tab is there when the vehicle supports the [MAVLink Gimbal Protocol v2](https://mavlink.io/en/services/gimbal_v2.html).

On a vehicle with several gimbals, selecting a camera in the **Camera** tab also selects the gimbal it is on, when the
camera reports it. If some gimbal has no such camera, select the gimbal to control under **Active Gimbal**.

### Quick controls

- **Look Forward** - Points the gimbal forward (0° pitch, 0° yaw relative to vehicle)
- **Look Down** - Points the gimbal straight down (-90° pitch)
- **Look at Home** - Points the gimbal towards the home position
- **Retract** - Sets gimbal to retracted position. This is not supported by all gimbals.
- **Hold Heading** - More info below
- **Gimbal Control Acquisition** - More info below

### Point the gimbal from the video {#gimbal_video}

While the video is in the foreground, also in full screen, move the gimbal with the mouse or a finger on it:

- **Hold** for half a second to point the camera at that spot. A ring fills meanwhile: let go before it is full to
  cancel.
- **Drag** to move the camera in that direction until you let go, faster the further you drag.

Moving the gimbal, from the video or in any other way, ends [target tracking](#tracking).

_QGroundControl_ needs the camera's field of view to point at a spot. It uses what the camera reports, or else the
**Horizontal FOV** and **Vertical FOV** under **Hold or Drag on Video** in the **Gimbal** tab. A camera that zooms
without reporting its new field of view turns too far while zoomed in: drag instead.

### Track a target {#tracking}

1. With the video in the foreground, press the tracking button in the camera strip. It turns blue, and the strip shows only how to choose the target.
2. Click the target on the video, or drag a box around it. The button turns green, and a green box marks what the camera
   tracks.

Press the button again to stop, or to cancel before you choose a target. To track something else, start again. Tracking
also ends when you move the gimbal, or when the camera loses the target: the strip then says **Target lost**.

You can't choose a target while a camera's thermal stream is the main picture beside its regular one, because the camera
tracks in its main video. Tap the [tile](video.md#video-tiles) of the regular video first.

### Hold Heading {#hold_heading}

The **Hold Heading** switch sets what the camera does when the vehicle turns:

- **On** (yaw lock) - The camera keeps facing the same compass direction: the gimbal turns the opposite way to the vehicle.
- **Off** (yaw follow) - The camera turns with the vehicle.

You can still move the gimbal while it holds its heading: it then holds the new one.

### Gimbal Control Acquisition

If the option "Show Acquire/Release control button" is set, a new **Acquire/Release Control** button will appear

- Click to request control from the current operator, or to release control if we have it.
- Control is typically needed before sending gimbal commands. If not in control, **it will be requested automatically** when sending other commands.

### Hold Heading with Look Forward and Look Down

By default, **Look Forward** and **Look Down** leave **Hold Heading** as it is. While it is on:

- **Look Forward** points the gimbal where the vehicle is heading, then holds that heading when the vehicle turns.
- **Look Down** points the gimbal straight down and keeps its current heading.

To have these commands turn **Hold Heading** off, turn off the setting "Keep Hold Heading on with Look Forward and Look Down".

## Video Stream {#video_instrument_page}

The **Video** tab of the [camera panel](#camera-strip) restarts the video, shows a grid or the
[live telemetry overlay](video_overlay.md#live-overlay) over it, and changes how the image fits the screen. Choose the
video source, or turn video off, in [Application Settings > Video](../settings_view/video.md#video-source).

The record button of the camera controls starts and stops a recording. A camera that can record video records it itself.
For any other camera _QGroundControl_ [records the video stream](video.md#record-video-stream-on-gcs).

A single photo the camera can't take itself (it can't capture images, or not in video mode) is saved by QGC instead,
from the video on display, to the `Photo` folder of the
[Application Load/Save Path](../settings_view/general.md#load_save_path). The JPEG records when it was taken and where
the vehicle was (EXIF date and GPS position).
