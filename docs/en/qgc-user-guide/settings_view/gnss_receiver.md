# GNSS Receiver

The _GNSS Receiver_ settings (**SettingsView > GNSS Receiver**) connect an external GNSS receiver over serial, Bluetooth, TCP, or UDP.
_QGroundControl_ can configure a supported receiver as an RTK base station whose corrections reach vehicles, or use a receiver's existing output for the ground station position.
If your RTK base stays on a tripod, you can carry a separate [position receiver](#position_receiver) for the ground station.
Corrections from NTRIP casters and UDP are configured in [RTK Corrections](ntrip_rtk.md).

## GNSS Receiver Status {#status}

The receiver status shows the connection, the receiver's fix and satellites, and any jamming or spoofing it reports.
An identified receiver family or output protocol is shown as _Detected_.
The **Antenna** is shown as _OK_, _Open_ or _Short_ when the receiver supervises its antenna and reports it (u-blox MON-RF or MON-HW, Septentrio ReceiverStatus); an open or shorted antenna turns the GNSS indicator orange, as jamming does.
Septentrio receivers report jamming and spoofing in RFStatus.
QGroundControl turns these messages on for a base it configures. In a passive receiver, turn them on with the manufacturer's software.
**Correction age** shows how old the RTK corrections in the receiver's position are. u-blox receivers report it only as a range, such as _1–2 s_.

### Connection details

The status shows when QGC opens the connection, identifies the receiver, and configures a base.
_Waiting for receiver data_ means the connection is ready but QGC has yet to decode a GNSS report.

Select **Show connection details** in the GNSS indicator or receiver settings.
The main receiver and the position receiver track their connections separately.

- **Attempts** counts connection attempts to this receiver. **Interruptions** counts unexpected losses after the receiver was ready. Selecting **Disconnect** does not count as an interruption.
- **Detection** and **Configuration** show how long each step takes in milliseconds. QGC hides any steps it skips.
- **First fix** measures the time from receiver readiness to the first fresh 2D or better GNSS fix. A saved base position or an extrapolated position does not count.
- **Uptime** starts when the receiver is ready. **Last GNSS data** shows how long ago QGC decoded a report. A recent report does not guarantee a position fix.
- **Total connected** adds up the time the receiver was ready across attempts. **Availability** shows that time as a percentage of the time since the first attempt. Setup and outages count toward the total time. Deliberate disconnects and pauses for permission do not.
- **Last disconnect** shows the local time of the latest unexpected loss. **Current outage** continues across failed retries. **Recovery time** shows how long it took to reach ready again.
- **Recent failures** shows the category and attempt number for the last five failures, newest first. QGC suggests a check for the most recent failure until the receiver is ready.

QGC warns of an **unstable connection** after three failures in one minute.
The warning clears when fewer than three failures remain in the last minute.

Select **Copy connection details** to copy a summary for support. It includes timing, counts, and failure categories.
It omits coordinates, device identifiers, network addresses, and raw error messages.

Select **Clear history** to reset this receiver's counters and recent failures.
A live connection stays open and counts as the first attempt. Its uptime and first fix remain visible.
Clearing history leaves the retry countdown unchanged.
QGC keeps the history in memory and clears it when you change receivers or restart the app.

Select **Record receiver data** to save everything the receiver sends to a file in the _Logs_ folder of your [application save path](general.md), for example to report a problem.
Recording continues when the receiver reconnects, and ends when you select **Stop recording**, close QGC or reach 256 MB.
To include receiver detection and configuration, start recording and then reconnect.
You can also record, and delete recordings, in [Analyze > GNSS Receiver](../analyze_view/gnss_receiver.md), which charts the fix, accuracy and signals over time.
The `.gnss` file holds the receiver's own data without changes, so other GNSS tools can read it. It shows where the receiver was, so share it only with people who may know that. It holds no NTRIP login.

### Satellite signals

In the GNSS indicator or the receiver settings, **Used / In view** shows how many satellites each receiver uses for its fix and how many it sees in each constellation.
A dash means the receiver did not report that count.
The base and the separate position receiver each show their own satellites.

Select **Signals** to see the sky plot and the signal of each satellite in [Analyze > GNSS Receiver](../analyze_view/gnss_receiver.md#satellites).
If a receiver reports totals without individual satellite details, the button is hidden.

## GNSS Receiver {#receiver}

The settings are:

- **Connect** / **Disconnect** (button): Connects the receiver with these settings, or disconnects it.
- **Receiver role:** _Configured base_ sets up a supported receiver as an RTK base station. _Passive_ uses a receiver's existing output without configuring it.
- **Forward receiver RTCM** (_Passive_ only): Sends the receiver's RTCM output to vehicles, for a receiver that is already a base station.
- **Receiver manufacturer** (_Configured base_ only): The receiver family QGroundControl configures as a base station.
  _Detect automatically_, the default, identifies the receiver each time it connects: QGroundControl listens to its output and sends read-only identification queries, at each rate the supported receivers use when **Baud rate** is _Auto_.
  On reconnect, QGC tries the last working receiver family and baud rate for that connection first.
  The status shows the current rate and which family QGC is checking.
  If the receiver or rate has changed, QGC continues the search. Any manufacturer or baud rate you select takes precedence.
  After three unsuccessful searches, QGC returns to the default search order. A successful connection resets the count.
  Before detection, QGC shows settings for every supported receiver. When it identifies the receiver, QGC warns if the selected base mode is unsupported.
  Select a manufacturer to configure only that receiver family.
  A manufacturer saved by a version without receiver roles only filtered the settings shown, so it resets to _Detect automatically_.
- **Receiver connection:** choose _Serial_ for a local port, _Bluetooth_ for the Bluetooth Classic Serial Port Profile (SPP), _TCP_ for a network port or serial-to-TCP bridge, or _UDP_ to listen for passive receiver output.
  Builds without serial port support connect a _Serial_ selection over TCP.
  - For **Bluetooth**, pair the receiver in your operating system's Bluetooth settings and make it discoverable.
    Select **Scan for Devices**, grant Bluetooth access if prompted, then choose the receiver by name and address.
    The list stays in place while you choose a device. Close and reopen it to see devices found while the list was open.
    QGroundControl keeps the saved address even if a later scan finds no devices. You can reconnect without scanning again.
    If a vehicle link or another GNSS receiver is using the same Bluetooth address, disconnect it before connecting this receiver.
    If you deny Bluetooth access, QGroundControl pauses automatic retries for the receiver. Allow Bluetooth access in system settings, then select **Connect**.
    **Forget Bluetooth device** clears the saved selection and leaves the operating system pairing intact.
    A Bluetooth serial adapter must already run at 115200 baud for a configured base or at the receiver's current rate for passive input.
    Bluetooth Low Energy (BLE) devices and iOS do not support this connection.
  - Enter the **Receiver host** and **Receiver TCP port** for the receiver or bridge.
    Set a bridge to 115200 baud for a configured base or to the existing rate for a passive receiver.
  - **Receiver UDP port:** The local port the receiver's output arrives on. The first sender is used until it stops sending.
  - **Serial device:** The receiver's port. The list names each port by its USB description, such as _u-blox GNSS receiver – /dev/ttyACM0_, and marks ports another connection, such as a vehicle link, uses as _(in use)_.
    Once a receiver has been set up as a base on a port, the list shows its model instead, such as _ZED-F9P HPG 1.51 (last used here)_. Without a unique serial number, another receiver may be plugged into that USB socket by now.
    On Linux, after connecting to a selected port, QGC saves a persistent USB link when available so it can follow a change in port number.
    It prefers a link tied to a unique serial number. Otherwise it follows the USB socket, so keep the receiver plugged into the same socket.
    If a different model answers where the RTK base was, QGC leaves it unchanged until you choose **Connect**. It cannot tell apart two receivers of the same model without serial numbers.
    For devices without serial numbers, the USB socket label (for example, _USB 3-9.3_) helps distinguish identical receivers.
    If two devices share a saved serial number, QGC stops using that USB link, even after a restart.
    Select the receiver's port and choose **Connect**. When a USB socket link is available, QGC uses it for reconnection and keeps a separate detection history for each socket.
    With a fixed baud rate in _Passive_ mode, QGC waits for a recognized NMEA, UBX, SBF, or RTCM frame before saving a persistent USB link.
    For a configured base with **Connect automatically** on, _Any RTK receiver on USB_ connects to the first receiver whose USB adapter is a known RTK receiver.
    On Android, where you allow each USB device separately, it passes over a receiver that you have not allowed while you have allowed another.
  - Set **Baud rate** to _Auto_ to probe a configured base or listen for data from a passive receiver.
    Use _Custom_ to enter another rate.
- **Base mode** (_Configured base_ only), as the receiver supports it:
  - **Survey-In:** The receiver surveys its own position.
    **Survey-In accuracy** (u-blox) is the position accuracy the survey must reach, and **Min observation time** how long it lasts at least.
    A Quectel receiver shows **Observation accuracy limit**, which filters each 1 Hz observation, and **Accepted observation time**, which counts the accepted observations.
    The limit does not guarantee the accuracy of the final position.
  - **Fixed position:** The base starts from a known position: **Base Position Latitude**, **Base Position Longitude**, **Base Position Alt (WGS84)** and, for u-blox, **Base Position Accuracy**.
    - By default, enter WGS84 latitude, longitude, and ellipsoid height.
      To use Earth-centered, Earth-fixed (ECEF) coordinates, change **Base position format** and enter X, Y, and Z in meters.
      **Copy XYZ** copies all three values with six decimal places.
      **Paste XYZ** accepts three numbers separated by spaces, tabs, line breaks, commas, or semicolons. Use a decimal point.
      If the paste fails, your pending edits stay unchanged.
      Review the converted latitude, longitude, and WGS84 ellipsoid height before selecting **Apply**.
      **Apply** becomes available once all three coordinates specify a point near the Earth's surface.
      **Reset** discards pending edits. Changing the format keeps the last applied position.
    - If the coordinates refer to a survey mark, set the antenna height to the vertical distance from the mark to the antenna reference point.
      Leave the antenna height at zero if your coordinates already refer to the antenna.
      When you enter an offset, check **Antenna ellipsoid height (WGS84)** to see the height QGroundControl will send to the receiver.
      If the mark is below −1,000 m or the antenna exceeds 10,000 m, a warning asks you to check the coordinates and units. You can still apply the position.
  - **Receiver-managed averaging:** The receiver averages its position for up to **Maximum averaging time**, without an accuracy guarantee (Unicore).
- **Constellations in corrections** controls which satellite observations a configured base sends to rovers.
  GPS stays enabled. On supported receivers, you can turn off GLONASS, Galileo, and BeiDou. The MB-Two also lets you turn off QZSS.
  Turning off GLONASS also disables its bias message when present.
  Fewer observations reduce bandwidth and may limit the satellites a rover can use for RTK. The base keeps tracking the same satellites.
  All options start enabled. Receivers without individual controls use their standard set, including when detected automatically.
  **GNSS Receiver Status** warns if the local base keeps sending observations for a constellation you turned off.
  The warning clears after five seconds without those observations. Forwarding continues.
- **Compact RTCM corrections (MSM4)** (u-blox): Sends MSM4 instead of MSM7 observations, about a third less correction bandwidth for slow telemetry links.
  If the base keeps sending MSM7 with MSM4 selected, or MSM4 with MSM7 selected, **GNSS Receiver Status** warns you.
  Two distinct observation epochs for the same constellation trigger the warning. It clears after five seconds without the unexpected format. Forwarding continues.
- **Allow flash save and restart** (Quectel): For the next connection only, lets QGroundControl save base settings to the receiver's flash and restart it.
  Without this permission, the receiver still restarts, and connecting fails unless its saved role and base settings already match.
  Changes may stay saved even if connecting fails. QGroundControl never performs a factory reset.
  In **Survey-In** mode, the receiver may also save the completed survey position itself.
  To use the receiver as a rover again, restore its role with Quectel QGNSS, or send `$PQTMCFGRCVRMODE,W,1` followed by `$PQTMSAVEPAR`.
- **Connect automatically:** On by default. QGroundControl connects the saved receiver when it starts, reconnects it with increasing delays when the connection is lost, and reconnects a serial receiver as soon as it is plugged back in.
  With _Any RTK receiver on USB_ selected, it connects to an RTK receiver detected on USB instead.
  The status counts down to the next attempt. Select **Retry now** to skip the current delay.
  If a USB receiver is unplugged, QGC waits for it to return.
  QGC checks the device again before retrying. If a flight controller or radio takes the saved base port, select the correct receiver and reconnect.
  **Disconnect** pauses automatic connection until you select **Connect** again or turn the setting back on.
  When off, the receiver connects only when you select **Connect**, and a lost connection is only reported.
  Automatic connections never save settings to the receiver's flash.

A warning in **GNSS Receiver Status**, also shown in the GNSS indicator's drop-down, explains a failed or lost connection.
If detection fails, check whether the link supports the requested baud rate and whether the receiver is sending data.
If QGC confirms the rate but cannot identify the receiver family, the message tells you whether it received NMEA, RTCM, or both.
Select _Passive_ to read the existing output. To send RTCM corrections to vehicles, also enable **Forward receiver RTCM**.
When a u-blox receiver reports that it produces more output than its connection carries, the message warns until 30 seconds after the last report: use a higher baud rate or turn on **Compact RTCM corrections (MSM4)**.

### RTK Base Station {#base_station}

A configured base can survey its own position, or start from a known position for the base station.
_QGroundControl_ forwards corrections only while the base reports a valid position, so output left over from an earlier survey cannot reach vehicles during a new survey.
The receiver status shows when corrections are on hold during Survey-In, receiver-managed averaging, or while the receiver confirms a fixed position.
The toolbar shows **Survey** during a survey or averaging, **Waiting** when corrections are otherwise on hold for a valid position, and **Base** when the position check allows forwarding.
Septentrio receivers are an exception: forwarding starts as soon as configuration succeeds.

If a configured base stops sending useful data, _QGroundControl_ warns after a few seconds but keeps the connection open for up to 30 seconds.
This lets a brief interruption pass without restarting a survey.
If the receiver stays silent or the connection fails, **Connect automatically** reconnects and configures the base again.
Receiver-specific errors can end the session sooner: a Trimble MB-Two base needs position messages to start setup, and a Unicore base needs status messages while averaging.
If those messages stop for more than five seconds, other traffic does not keep the session open.

#### Reconnecting to a u-blox survey

Before changing a u-blox base, _QGroundControl_ checks for an active or completed survey.
If the receiver does not answer, configuration stops.
On a ZED-F9P running HPG 1.13, _QGroundControl_ can proceed if a separate settings query confirms that time mode is off.
If a survey exists, automatic connection pauses and **GNSS Receiver** settings show your options.
The warning includes the elapsed survey time, mean accuracy, and receiver limits when available.
For a base discovered on USB, select its device and connect again to see the options.
If the limits differ, compare the receiver's settings with the values requested by _QGroundControl_.
If the USB device changes, connect again to check the new receiver's survey.
Check the physical receiver before making a choice if the warning says the USB serial number is missing or shared.

- Choose **Leave receiver unchanged** to dismiss the warning and keep automatic reconnection paused.
  The receiver can continue surveying on its own.
- If the antenna has stayed in place, select **Use existing survey**.
  In **Survey-In** mode, _QGroundControl_ checks that the receiver's minimum duration and accuracy limit match your settings.
  It keeps the observations and resumes reporting progress or uses the completed position.
  If verification fails, the survey stays on the receiver.
- To discard the observations, check **Discard the receiver's survey and all its observations** and select **Start new survey** or **Use fixed position**.
  This permission applies to one connection attempt.

#### Survey-In progress

During Survey-In, open the GNSS indicator or **GNSS Receiver** settings to check progress.
The status uses the settings from the start of the connection.
For a survey with a time bar, **minimum met** means the receiver has collected the required observation time.
The receiver decides when the survey is complete, even if the progress bars are full.

- **u-blox** must reach both the minimum observation time and the position accuracy limit.
  The status explains whether the survey needs more time, a better position estimate, or confirmation from the receiver.
  The accuracy bar fills as the reported error decreases and can move back if the estimate gets worse.
  If the error still exceeds the limit three minutes after the minimum time, the status warns you to check the antenna's view of the sky.
  The toolbar shows **RTK!** and, when no vehicle GPS is available, **Overdue**.
  Corrections stay on hold until the receiver confirms a valid base position.
- **Accepted observation time** counts samples that pass the receiver's filter, so the time bar can pause while the receiver rejects samples.
  The observation filter does not set a target for the final position accuracy.
- **Averaging** shows elapsed time without a progress bar for receivers that report when averaging ends.
  If the receiver supports a configurable averaging duration, the status also shows that target.

::: info
When starting a new survey on a u-blox base, _QGroundControl_ restarts GNSS navigation so that measurements from the previous site do not carry over.
A u-blox base may send its position in an RTCM message as soon as the survey completes.
The satellite observations the rover needs for RTK can take another minute or more to arrive.
For more information see [RTK GPS](https://docs.px4.io/main/en/gps_compass/rtk_gps.html) (PX4 docs) and [GPS- How it works](http://ardupilot.org/copter/docs/common-gps-how-it-works.html#rtk-corrections) (ArduPilot docs).
:::

::: tip
After a survey, review the latitude, longitude, and WGS84 ellipsoid height in **GNSS Receiver** settings.
In the toolbar drawer, select **Show surveyed position** to see the coordinates.
Select **Save Survey Position** to keep the result.
If the receiver omits the height or accuracy, you can still see the reported coordinates and the status explains why saving is unavailable.
Select **Fixed position** to start the base from the saved position next time.
The values persist across QGC reboots until they are changed.
:::

#### Saved base sites

If you use a base at several locations, save each one under a name.
A site includes latitude, longitude, WGS84 ellipsoid height, antenna height, and accuracy.
Sites saved in earlier versions use zero antenna height. Saving a survey also sets this offset to zero because the receiver surveyed the antenna position.
You can keep up to 50 sites with names of up to 64 characters.

- After a survey, enter a new **Site name** and select **Save Survey Position**.
  Leave the name blank to update the fixed position without saving a site.
- To save an exact position measured with RTK corrections, see [Measuring a base site with RTK](#measure_site).
- To save coordinates you entered, select **Fixed position**, enter a name, and select **Save Site**.
- To overwrite a saved site from either screen, enter its name, select **Replace Site** and confirm.
  If the position or the saved sites change while you decide, QGroundControl asks again.
- To return to a site, select **Fixed position** and choose a saved site.
  Review its coordinates, WGS84 ellipsoid height, antenna height, and accuracy. In the toolbar drawer, select **Show saved position** to see these values.
  The panel shows whether they match the configured fixed position. Selecting a name alone leaves the settings unchanged.
  If the values differ, disconnect the receiver and select **Use Site** to apply them for the next connection.
- To remove a site, select **Delete Site** and confirm.
  Removing a site keeps the current fixed position and any active connection.

#### Measuring a base site with RTK {#measure_site}

A survey can be off by a meter or more, and that error carries over to the vehicle's absolute position.
If RTK corrections are available, such as from an [NTRIP](ntrip_rtk.md) service, use them to measure where the base antenna stands:

1. Place the antenna where the base will be. It must not move afterwards.
2. Connect the receiver with the [Passive](#passive) role and turn on **Send corrections to this receiver**. A [position receiver](#position_receiver) also works.
3. Wait until **Receiver Fix** shows _3D RTK GPS Lock (fixed)_, then select **Average position for a base site**.
   Choose an **Averaging time** from 1 to 60 minutes first. Averaging stops if the RTK fix is lost or the position moves by more than 25 cm.
4. Enter a **Site name** and select **Save Site**. This does not change the current fixed position.
5. Select **Start base at this site**. _QGroundControl_ makes the site the fixed position, changes the receiver's role to _Configured base_ and reconnects.
   If the receiver cannot be set up as a base, select **Return to Passive** to read its position again.
   To start the base later or with another receiver, select the _Configured base_ role and **Fixed position**, choose the site, select **Use Site** and connect.
   Do the same after averaging with the position receiver, or over UDP, which cannot configure a base: connect that receiver over serial, Bluetooth or TCP.

The receiver must report its accuracy in meters and its ellipsoid height. An NMEA receiver needs GST output for that.

::: warning
The site is in the coordinate system of the corrections, and is only as accurate as the base that sent them.
A national NTRIP service often uses a regional system, which can differ from WGS84 by a meter or two.
RTK between this base and its vehicles is not affected, but waypoints and maps from another coordinate system will be offset by that difference.
:::

#### Checking a fixed position

When you connect in **Fixed position** mode, QGroundControl compares the coordinates and ellipsoid height with an independent receiver fix when available.

- **u-blox** restarts GNSS navigation to clear the previous base position, then waits up to 30 seconds for a 3D fix.
  QGroundControl holds corrections during the check. Disconnecting cancels the check and stops setup.
  Both the horizontal and vertical accuracy estimates must be within 50 m.
  If no suitable fix arrives, the base starts with the configured position and the status says the check was unavailable.
- The **MB-Two** uses the position it reports before QGroundControl sets the base coordinates.
- Other receiver families skip this comparison.

The GNSS receiver status shows the distance between the two positions in your preferred distance units.
For u-blox, it also shows the estimated accuracy of the measured position, since the first fix after the restart can be tens of meters off.
If it exceeds 50 m (about 164 ft), the toolbar shows **RTK!**.
Corrections still use the configured position.
Verify the selected site, coordinate signs, and WGS84 ellipsoid height before relying on the corrections.
The check can catch a wrong site or a typing mistake. A nearby fix does not establish survey accuracy.

QGroundControl also compares the antenna position configured for this connection with the position the local fixed base sends in RTCM 1005 or 1006.
When station IDs are interleaved, the check follows the station supplying the observations. It waits for that station's coordinates after a handover.
A difference greater than 10 cm shows **Check site** and **RTK!**. Check the site and antenna height. Forwarding continues.
The warning separates horizontal distance from height difference. A negative height difference means the receiver reports an antenna below the configured position.
This comparison uses the antenna reference point directly. The separate height in RTCM 1006 is already accounted for.
A match confirms what the base sends, even if no independent fix was available. It cannot establish that the site is correct.
The comparison clears when the base disconnects, after five seconds without corrections, or after 60 seconds without another valid station position.

### Passive Receiver {#passive}

An external GNSS receiver connected over serial, Bluetooth, TCP or UDP can provide the ground station position.
The _Passive_ role uses the receiver's existing output without configuring it. QGC sends it nothing unless you turn on **Send corrections to this receiver** or select [Set up as position receiver](#set_up_position):

- The receiver may output standard NMEA, u-blox UBX or Septentrio SBF; QGC identifies the protocol from the data and shows it as _Detected_ in the receiver status.
  When a receiver sends both NMEA and a binary protocol, positions come from the one recognized first, until it stops reporting positions.
  For NMEA, enable **GGA** or **GNS**. QGroundControl combines each fix with speed, course and accuracy when available.
  For a GNS fix, QGroundControl uses the strongest mode reported across all constellations, even when GPS itself is unused.
  If the receiver sends both sentences for the same time, QGroundControl takes the position and fix quality from the first one.
  A combined GNS report (GNGNS) can update the satellite count even if a single constellation reports first.
  An unavailable count leaves the earlier count unchanged. An explicit zero replaces it.
  After two consecutive fixes with a late GNGNS satellite count, QGroundControl waits for that report before publishing the position.
  If a GSA or GNS sentence reports a loss for just one constellation, QGroundControl keeps the combined fix.
  A receiver-wide loss clears the fix immediately.
  QGroundControl ignores out-of-order fixes and loss reports while the receiver clock is current.
  After five seconds without a timed navigation message, QGroundControl accepts a change in receiver time, even if the clock moved backward.
- Turn off **Forward receiver RTCM** to use the receiver only for the ground station position.
- <a id="send_corrections"></a>Turn on **Send corrections to this receiver** (_Serial_, _Bluetooth_ and _TCP_) to improve the ground station position with the [RTK corrections](ntrip_rtk.md) selected for vehicles.
  The receiver must support RTK and accept RTCM on this connection. The receiver status shows _RTK float_ or _RTK fixed_ once it uses them, and warns if it has not used any after 30 seconds.
  A connected receiver with this option on also starts NTRIP when **Connect only with a vehicle** is on.
  QGC never sends a receiver its own RTCM output. If the connection is too slow, QGC leaves out corrections and the position keeps updating.
- Select the connection (**Serial** with the receiver's baud rate, **Bluetooth**, **TCP**, or **UDP** with the port QGC listens on).
  With the baud rate on **Auto**, QGC listens at 115200, 9600, 38400, 4800, 57600, 19200, 230400, 460800 and 921600 baud, for up to 2.2 seconds each, until NMEA, UBX, SBF, or RTCM data arrives.
  On reconnect, QGC listens at the last rate that worked for passive input on that port first.
  QGC sends nothing to the receiver while it listens.
  The status shows the current rate and its place in the list, skipping rates the link cannot use.
  After connecting, _Receiver_ shows the rate that worked.
  When no rate carries such data, connecting fails after about 20 seconds and names the rates that were tried.
  Listening can miss a receiver that reports less often than every two seconds, so select the rate of such a receiver.

A passive receiver stays connected while it reports no position.
After a few seconds, the message below the settings distinguishes between no data, unrecognized data and a recognized protocol without position messages.
Check the device, baud rate and whether another program is using the receiver. For a recognized protocol, enable NMEA GGA or GNS, u-blox NAV-PVT or Septentrio PVTGeodetic output.
A u-blox receiver that QGC configured as a base station keeps its USB NMEA output, so it also works as a passive receiver afterwards.
Until you turn the receiver off and on, its position stays fixed at the base position. QGC shows that as _Static (fixed)_ when the receiver's UBX output is also on, as it is after QGC set up the base.
_QGroundControl_ then does not use the position for the map, _Follow Me_ or _Remote ID_. With _Best available_ selected as the [source](#gcs_position), it uses this device's position instead.
To use the receiver for its own position without turning it off, [set it up as a position receiver](#set_up_position).
A base whose RTCM is forwarded is expected to stay in place, so its position still counts as the ground station's.

#### Set Up as Position Receiver {#set_up_position}

**Set up as position receiver** appears in the receiver status when a connected passive receiver reports no position, or is still set up as a base.
It works with u-blox receivers of generation 9 and later (protocol version 27 and later) over serial, Bluetooth or TCP. QGroundControl:

- turns off base mode, which ends a survey, and the base's correction output
- replaces the _stationary_ motion model of a base with the default one
- turns on UBX position and satellite output instead of NMEA, and lets the receiver use [corrections](#send_corrections)

The changes are temporary. The receiver's saved settings and its baud rate stay the same, and return when you turn it off and on.
If base mode is saved in the receiver, turn it off with the manufacturer's software instead.
The button is hidden while **Forward receiver RTCM** is on, because that receiver may be a base on purpose.
A receiver that sends nothing at all is only connected with its baud rate selected, not with **Auto**.

A separate _NMEA GPS Device_ from an earlier version becomes a passive receiver, unless RTK GPS auto-connect had been turned on explicitly or an RTK receiver's serial device was saved.
In that case the RTK base station stays the receiver; select the NMEA device again with the _Passive_ role to use it instead.

## Position receiver {#position_receiver}

Enable **Use a position receiver** to track the operator independently of the RTK base.
The second receiver also works when the main receiver is disconnected.

1. Use the manufacturer's tool to enable NMEA, UBX, or SBF position output.
2. Select **Serial**, **Bluetooth**, **TCP**, or **UDP** and choose a different device or network endpoint from the main receiver.
   Both Bluetooth pickers show the same scan results. Choose a different address for each receiver, even if their names match.
   For serial input, **Auto** listens for the [passive receiver](#passive) without sending commands.
3. Select **Connect** and check **GCS Position**.
   The **Using** field shows _Position receiver_ once QGC is using its fix.

QGC reconnects the saved position receiver at startup and after a connection loss.
On Linux, QGC follows the same USB links as the main receiver.
Use the same socket if the receiver lacks a unique USB serial number.
**Disconnect** pauses reconnection and lets you edit the connection.
The toolbar GPS dropdown shows both receivers and lets you reconnect the position receiver independently.

While this option is enabled, QGC never uses the base antenna as the ground station position, even if you disconnect the position receiver.
With **Best available**, QGC falls back to the device's own location when available.
**GCS Position** shows when QGC uses this fallback.
If the device still has a fix, QGC switches back after the position receiver has held a usable fix for five seconds.
With **GNSS receiver**, the ground station has no usable position until the position receiver has a fresh, accurate fix.
**This device** ignores both external receivers.
Turn off **Use a position receiver** to let the main receiver supply the ground station position again.

Automatic RTK base discovery skips the saved USB device, including its other serial interfaces, even when the position receiver is off.
To allow discovery to use it as a base, disconnect the position receiver and select **Forget device**.
You can also select a different serial device to replace the saved one.

The position receiver never forwards RTCM to vehicles.
It can receive corrections, including those from your own RTK base: turn on [Send corrections to this receiver](#send_corrections).
For NTRIP GGA reporting, the ground station source follows **GCS Position**, while the RTK receiver source still uses the main receiver.

## GCS Position {#gcs_position}

_QGroundControl_ will automatically use an internal GPS to display its own location on the map with a purple `Q` icon (if the GPS provides a heading, this will be also indicated by the icon).
It may also use the GPS as a location source for _Follow Me Mode_.
If the position is lost, for example because the device is stationary and stops reporting or the GNSS receiver is unplugged, the map dims the icon at the last known position and hides the heading.
On Android and Linux, the dimmed icon can also show the device's last known position until the first fix, while it is less than an hour old.
The dimmed icon is for reference only. _Follow Me Mode_ and automatic home updates still require a fresh position.

### Heading {#gcs_heading}

The icon points in the ground station's heading, which _QGroundControl_ takes from the first of these that is available:

1. The antennas of a dual-antenna GNSS receiver, which also work while the ground station stands still.
2. The direction of travel, while the ground station moves.

**Heading** under **GCS Position** shows the value and which of these it comes from.

For a dual-antenna receiver, turn on its heading output with the manufacturer's software; _QGroundControl_ does not configure it.
Connect it as a [passive](#passive) or [position](#position_receiver) receiver. It can report the heading as:

- NMEA **HDT** or **THS**.
- Unicore **UNIHEADINGA**, with fixed ambiguities.
- u-blox **UBX-NAV-RELPOSNED**, from a receiver in moving base mode with an RTK fixed solution. An ordinary RTK rover reports the direction from its base station instead, which is ignored.
- Septentrio SBF **AttEuler**, with fixed ambiguities. Add **AttCovEuler** to have inaccurate headings ignored.

If the receiver sends both NMEA and a binary protocol, send the heading in the protocol shown as _Detected_.

The heading is the direction between the two antennas. If they are not mounted along the direction the ground station faces, set **Antenna heading offset** to the difference, for example 90 if the ground station faces 90° clockwise from the reported heading.
_Follow Me_ also uses this heading, so a vehicle keeps its place beside you while you stand still. Without it, _Follow Me_ uses the direction of travel.

::: info
Heading has been tested with simulated data only, not with a dual-antenna receiver.
:::

_Follow Me_ and [automatic home updates](fly_view.md) use the ground station's altitude only if its reference is known.
_QGroundControl_ converts a height above the WGS84 ellipsoid, which Android devices report, to an altitude above mean sea level with the EGM96 geoid model. The result is accurate to about a meter.
If the device reports an altitude of unknown reference or no altitude, _QGroundControl_ uses the vehicle's home altitude instead.
If neither altitude is available, _Follow Me_ skips the update.
_Follow Me_ sends each new position once, so a vehicle can lose its target if the ground station's position updates less than once every three seconds.
For ArduPilot vehicles, _Follow Me_ always uses the vehicle's home altitude.
While you stand still, it keeps sending them your last direction of travel, unless a dual-antenna receiver reports your heading.
Automatic home updates wait for the vehicle to report its home altitude, then use the current ground station position if it is still fresh.
If the vehicle was not ready to accept an earlier home update, _QGroundControl_ tries once more when the vehicle reports home.
If the ground station moves while an automatic update is pending, _QGroundControl_ sends the latest fresh position once the vehicle accepts the previous update.
If you select _Set home here_ while a previous home command is pending, _QGroundControl_ waits for the vehicle's response.
If the previous command times out, _QGroundControl_ cancels your queued selection and notifies you.
Check the vehicle's home position before trying again.

A connected GNSS receiver can provide the ground station position instead; use the [Passive](#passive) role for a receiver that only does that.
The settings are:

- **Source**: _Best available_ uses the GNSS receiver while it has a fix and falls back to this device; select _GNSS receiver_ or _This device_ to use only one.
- **Satellites**: How many satellites the source in use receives and uses for its position, and whether their signal is too weak for a fix. For this device, it is available only on Android.
