# Supported Firmware Versions

QGroundControl supports the following firmware versions and newer:

| Firmware   | Minimum version |
| ---------- | --------------- |
| PX4        | 1.14            |
| ArduCopter | 4.5             |
| ArduPlane  | 4.5             |
| ArduRover  | 4.5             |
| ArduSub    | 4.5             |

These versions are fixed for a QGroundControl release. They are only raised in a new release, and the change is listed in [What's New](whats_new.md).

## Older Firmware

A vehicle with older firmware still connects, so you can read its parameters, download its logs and update its firmware.
QGroundControl shows a warning each time the vehicle connects, which stays open until you close it.
Older versions are unsupported and untested: some features may not work correctly.

The warning is also shown if the vehicle does not report its firmware version. It is not shown over high latency links or for log replay, where QGroundControl does not request the version.

To update the firmware see [Loading Firmware](../setup_view/firmware.md).
