# ArduCopter Tuning

The _Tuning_ page (**Vehicle Config > Tuning**) is shown for Copter and helicopter vehicles.
It only shows settings the connected vehicle has, and changes are written to the vehicle immediately.
The per-axis rate gains, with live response charts, are on the _Tuning - Advanced_ page.

The Summary page shows the roll/pitch sensitivity, the AutoTune axes and the in-flight tuning parameter.

## Flight Response

Adjust the flight characteristics by moving the desired slider to the left or right:

- **Roll/pitch sensitivity** — slide right if the copter is sluggish, left if it is twitchy.
  The slider sets `ATC_RAT_RLL_P`, and the same value is copied to `ATC_RAT_RLL_I`, `ATC_RAT_PIT_P` and `ATC_RAT_PIT_I`.
- **Climb sensitivity** — slide right to climb more aggressively, left to climb more gently.
  The slider sets `PSC_ACCZ_P` (`PSC_D_ACC_P` from ArduPilot 4.7), and the I gain is set to twice its value.
- **RC roll/pitch feel** — `ATC_INPUT_TC`: slide left for crisp control, right for soft control.
- **Motor spin** — how fast the motors spin when armed (`MOT_SPIN_ARM`) and the minimum thrust in flight (`MOT_SPIN_MIN`).
  Spin while armed should be lower than minimum thrust.

## AutoTune

AutoTune is used to automatically tune the rate parameters in order to provide the highest response without significant overshoot.

Performing an AutoTune:

- Select which axes you would like to tune (`AUTOTUNE_AXES`).

  ::: tip
  Tuning all axes at once can take a significant amount of time, which may cause you to run out of battery.
  To prevent this choose to tune only one axis at a time.
  :::

- Choose the transmitter channel (7 to 12) whose switch starts AutoTune.
  The page sets that channel's `RCn_OPTION` to AutoTune.
  Ensure that switch is in low position before taking off.

- Take off and put the copter into AltHold.

- Turn on AutoTune with your transmitter switch.

- The copter will twitch around the specified axes for a few minutes.

- When AutoTune completes the copter will change back to the original settings.

- Move the AutoTune switch back to low position and then back to high to test the new settings.

- Move the AutoTune switch to low to test previous settings.

- To save new settings, land and disarm while AutoTune switch is in high position.

Note:

- Since AutoTune is done in AltHold your copter must already have a tuning which is minimally flyable in AltHold.
  You can cancel AutoTune at any time by moving the AutoTune switch back to low position.
- You can reposition the copter using your transmitter at any time during AutoTune.

### In-Flight Tuning

This is an advanced option which allows you to tune a flight control parameter using one of your transmitter dial channels.
Select the parameter to tune (`TUNE`) and specify the min/max for the values to assign to the dial (`TUNE_MIN`, `TUNE_MAX`).
The dial is the channel whose `RCn_OPTION` is _Transmitter Tuning_ (channel 6 on older firmware).
