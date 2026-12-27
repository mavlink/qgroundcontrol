# Camera Tools

The camera tools are used to capture still images and video, and to configure the camera.

The camera capture and configuration options depend on the connected camera.
The configuration options open when you click the information strip below the toolbar (it starts with a gear icon), which shows the camera's
storage, battery and exposure settings. With several vehicles connected, use the gear icon of the camera panel instead.
For a camera that can track a target, the strip's tracking button, beside the full screen button, turns tracking on
(red) or off; while it is on, click or drag on the video to choose the target.
The configuration for a simple autopilot-connected camera are shown below.

When connected to camera that supports the [MAVLink Camera Protocol](https://mavlink.io/en/services/camera.html) you can additionally configure and use other camera services that it makes available.
For example, if your camera supports video mode you will be able to switch between still image capture and video mode, and start/stop recording.

::: info
Most of the settings that are displayed depend on the camera (they are defined in its [MAVLink Camera Definition File](https://mavlink.io/en/services/camera_def.html)).

> A few common settings at the end are hard-coded: Photo Mode (Single/Time Lapse), Photo Interval (if Time Lapse), Reset Camera Defaults (sends a reset command to the camera), Format (storage), and for a camera with a video stream, Grid Lines, Telemetry Overlay and Display Fit (under Video Display)
> :::

## Video Stream {#video_instrument_page}

The video page is used to enable/disable video streaming.
When enabled, you can start/stop the video stream, enable a grid overlay or the [live telemetry overlay](video_overlay.md#live-overlay), change how the image fits the screen, and record the video locally with QGC.

A single photo the camera can't take itself (it can't capture images, or not in video mode) is saved by QGC instead,
from the video on display, to the `Photo` folder of the
[Application Load/Save Path](../settings_view/general.md#load_save_path). The JPEG records when it was taken and where
the vehicle was (EXIF date and GPS position).
