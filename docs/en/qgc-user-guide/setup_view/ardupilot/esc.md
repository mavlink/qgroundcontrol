# ESC (ArduPilot)

The ESC page configures the motor output sent to the Electronic Speed Controllers and calibrates them.
The page only shows settings the connected vehicle has.

## Motor Output

- **Output** — the output protocol (Normal PWM, OneShot, DShot and others), the PWM range, and the spin levels when armed, at minimum and at maximum (`MOT_*`).
  QuadPlane uses the VTOL motor settings instead (`Q_M_*`).
- **DShot** — the DShot ESC type and output rate. Shown while a DShot output type is selected.

## Calibration

::: warning
Remove all propellers before calibrating ESCs.
:::

On Copter, click **Calibrate** to set `ESC_CALIBRATION = 3`, then follow the steps on the page.
The ESCs learn the throttle range at the next boot.

On QuadPlane, _VTOL ESC calibration_ (`Q_ESC_CAL`) passes the throttle straight to the VTOL motors in QStabilize while disarmed, for calibrating them.
Set it back to _Disabled_ afterwards.
