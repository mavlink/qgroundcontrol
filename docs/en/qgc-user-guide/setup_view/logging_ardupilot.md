# Logging (ArduPilot)

The _Logging_ setup page (**Vehicle Config > Logging**) configures where the flight controller writes its log, what it logs and when.
Download logs from **Analyze Tools > Onboard Logs**.

The page only shows settings the connected vehicle has.
The choices, units and limits of each setting come from the vehicle's parameter metadata.
Changes are written to the vehicle immediately and can be made in flight.

## Logging

- **Backends** — where the log is written (`LOG_BACKEND_TYPE`): a file on the SD card, a MAVLink stream, and/or onboard flash (Block). Several can be selected.
- **Logged data** — the message groups written to the log (`LOG_BITMASK`). More groups make larger logs.
- **While disarmed** — whether to log before arming (`LOG_DISARMED`), the logging rate limit while disarmed (`LOG_DARM_RATEMAX`), and whether to start a new log file on each disarm (`LOG_FILE_DSRMROT`).
- **EKF** — extra estimator data for EKF replay (`LOG_REPLAY`, which also needs logging while disarmed) and the EKF3 logging detail (`EK3_LOG_LEVEL`: 0 logs everything, 3 turns EKF3 logging off).

## Backends

Each backend has its own row:

- **File** — the rate limit (`LOG_FILE_RATEMAX`), buffer size (`LOG_FILE_BUFSIZE`, also used by Block), the maximum number of log files (`LOG_MAX_FILES`), the free space to keep by deleting old logs (`LOG_FILE_MB_FREE`), and the write timeout (`LOG_FILE_TIMEOUT`).
- **MAVLink** — the rate limit (`LOG_MAV_RATEMAX`) and buffer size (`LOG_MAV_BUFSIZE`).
- **Block** — the rate limit (`LOG_BLK_RATEMAX`), on boards with a dataflash chip.

A rate limit of 0 disables the limit.
Select **In Use** to hide the backends that are not selected and the disarmed logging settings while it is off.

The Summary page shows the selected backends and whether the vehicle logs while disarmed.
