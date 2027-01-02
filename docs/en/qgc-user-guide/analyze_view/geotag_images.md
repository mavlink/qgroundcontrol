# GeoTag Images (Analyze View)

The _GeoTag Images_ screen (**Analyze > GeoTag Images**) allows you to geotag images from a survey mission using information in the flight log.

::: info
Both _PX4_ (`.ulg`) and _ArduPilot_ (`.bin`) logs are supported.
The log must contain camera capture records: `camera_capture` for PX4 or `CAM` for ArduPilot.
:::

Select the log file, image directory and (optionally) output directory for geotagged images using the buttons provided.
Click **Start Tagging** to generate the geotagged images.
