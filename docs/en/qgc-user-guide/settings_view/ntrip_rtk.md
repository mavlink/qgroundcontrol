# RTK Corrections

Configure where RTK corrections come from and how they reach vehicles: the built-in NTRIP client, a local base station, or RTCM received over UDP.

## Corrections status

Shows the selected correction stream and its data rate, whether it comes from a local receiver, NTRIP, or UDP.
**Message Types** lists each routed RTCM message ID and count. Once enough messages arrive, it also shows the recent rate (for example, `5 Hz` or `every 10 s`).
If a message type stops arriving, its count remains but its rate disappears. Counts reset when the stream changes or goes five seconds without corrections.
The NTRIP panel counts incoming messages separately, before filtering.

**Constellations** lists satellite systems with observations in the selected stream during the last 30 seconds.
For RTCM multiple signal messages (MSM), each number counts satellites with signals in the latest observation epoch.
For legacy GPS (1001–1004) and GLONASS (1009–1012) messages, the count comes from the latest complete message.
QGC excludes empty or incomplete observations from these counts.

After 30 seconds of continuous corrections, QGC warns if the stream has no recent observations or has never provided a valid base position (1005 or 1006).
For GLONASS observations, QGC also checks for code-phase biases (1230).
The base position and biases must match the station ID in the observations. When the station changes, QGC clears the previous satellite counts and hides the previous base position.
Check the selected NTRIP stream and any message filter. These diagnostics use the messages that pass the filter and reset when the selected stream changes or goes stale.

**Queued to vehicle links** totals the bytes QGC has queued across all eligible links since startup.
If a link rejects all or part of a frame, **Link frames** shows the complete and incomplete counts since startup.
Sending a frame over two links counts twice. Vehicles sharing one link count once. These counters measure queueing and cannot confirm reception.
Check **Vehicle fix** to see what each vehicle reports. A vehicle can receive data and still have a 3D fix or an RTK float fix.
When available, **RTK Baseline** and **RTK Correction Rate** show the values reported by that vehicle.

If a selected vehicle reports RTK float or fixed when QGC queues a complete frame to its link, QGC warns once when the stream has been stale for another 10 seconds (about 15 seconds since the last frame).
The warning lists the affected vehicles that are still selected and connected. QGC tracks the last complete frame for each vehicle separately.
Fresh input restarts the timer even if a link rejects a frame. Turning off the source cancels a pending warning. QGC keeps monitoring during receiver failures and NTRIP retries.
With speech enabled, QGC announces the interruption. It announces recovery once it queues a complete frame for each affected vehicle still selected and connected.
Check **Vehicle fix** to confirm that a vehicle has regained an RTK fix.

**Station ID** identifies the reference station for the current observations. If the stream switches stations, the previous ID appears in parentheses.
If the same physical station reports a position change of at least one meter, QGC shows a warning for 30 seconds. Check the base coordinates before relying on them.
QGC checks both individual jumps and gradual displacement from the first position or the position at the last warning. Small movements back and forth do not add up.
QGC skips this warning for stations marked as computed, such as virtual reference stations.
**Base position age** measures time since the last valid position report from that station.
**Antenna height** shows the vertical distance from the survey marker to the antenna reference point when a station sends RTCM 1006. The reported coordinates already refer to the antenna.
If the station alternates between RTCM 1005 and 1006 for the same point, the antenna height remains available for 60 seconds after the last 1006.

**Base latitude**, **Base longitude** and **Ellipsoid height (WGS84)** appear when the selected stream delivers a valid RTCM 1005 or 1006 message.
Ellipsoid height uses the WGS84 ellipsoid as its zero point. It can differ from altitude relative to mean sea level.
**Base distance from GCS** uses the current ground station position and your configured distance units.
The base position, antenna height and distance clear when the stream changes or goes stale.
If observations continue for 60 seconds without another position report, QGC marks the position stale and hides those values until the next report. This does not interrupt forwarding.

To see the base on the map, enable **Show RTK base station on map** in [Fly View Settings](fly_view.md#general).
The full-size 2D and 3D maps show **B** for a physical base and **V** for a computed reference station, such as a virtual base.
When the base and launch markers overlap, one label moves below its pin tip so both locations remain accurate.
Before connecting a vehicle, select **Center Base** beside the map controls to center the map on the station at the current zoom.
A dashed line connects the base to the active vehicle when its position is available on a live link. Select **Fit RTK** to bring both into view, including the vehicle at its displayed altitude in 3D.
If you keep the map centered on the vehicle, automatic centering resumes after 10 seconds.
The label shows the baseline length reported by that vehicle when there is room between the markers. Zoom in to reveal the label if the markers are close together.
After a change of source, station or active vehicle, the label waits for a new baseline report. A line alone does not confirm correction reception.
If communication with the vehicle stops, the line and label disappear. The base marker stays visible while the correction stream supplies a recent position.
Turn the setting off before sharing the map if you want to hide the base location.

The toolbar GNSS indicator also offers **Connect** once an NTRIP server is configured.

## NTRIP connection

Select **Connect** to start receiving corrections from the configured caster.
Select **Cancel connection** to stop an attempt in progress or **Cancel reconnect** to stop automatic retries.
When a retry is scheduled, the connection panel counts down the seconds until the next attempt.
The panel shows the current mount point, message and byte counters, and the age of the last correction.
Select **Disconnect** to stop streaming and edit the server settings.

## NTRIP server

| Setting | What to enter or select |
| --- | --- |
| **Host address** | Caster hostname or IP address |
| **Server port** | Caster port (default 2101) |
| **Username** and **Password** | Your account details if the caster requires a login |
| **Use TLS encryption** | Enable TLS when the caster supports it to protect your login and position reports. |
| **Accept self-signed certificates** | Enable this for a trusted caster that uses a self-signed certificate. QGC saves the first certificate and rejects a different one on later connections. Turn this option off to forget the certificate. |
| **Connect only with a vehicle** | Wait for a live vehicle before streaming. QGC keeps the stream open for 10 seconds after the last vehicle disconnects so a brief interruption can recover. |
| **Data limit** | Stop the stream after downloading a specified number of MB. Enter 0 for unlimited use. |

Enter an IPv6 address with or without brackets, for example `2001:db8::1`.
For a link-local address, include the local interface, for example `fe80::1%eth0`.
QGC keeps the interface name local and displays the address in brackets beside its port.

### Data limits

By default, QGC can stream without a vehicle and has no data limit.
With a limit set, **Session download** tracks incoming data across reconnects, backup casters, and waits for a vehicle.
One MB is 1,000,000 bytes. QGC counts HTTP headers, framing, and rejected data.
The count excludes browsing, outgoing GGA reports, and network overhead.
The panel warns you when the download reaches 80% of the limit.
QGC stops on the read that reaches the limit, so the amount received can exceed it slightly.

Select **Retry**, disconnect and reconnect manually, or restart QGC to reset the count.
Raising or removing a reached limit resumes the stream with the existing count.

### Caster compatibility

QGC starts with NTRIP v2. If the caster closes the connection without answering, QGC tries once with a v1 request using the same TLS and login settings.
QGC remembers the last 16 casters that accepted v1 across restarts. This applies to both browsing and streaming.
If a caster refuses a v1 request, the next connection starts with v2 again.

## NTRIP mount point {#ntrip-mountpoint}

Enter a stream name in **Mount Point** or select **Browse** to fetch the caster’s list.
Select **Cancel Browse** to stop a pending request. Connecting also cancels the request.
Type part of a name or description to filter it.
QGC sorts the list by distance from the active vehicle, or from the ground station when the vehicle position is unavailable.
Without either position, QGC keeps the caster’s order.

QGC accepts a list without an end marker if the caster sends at least one valid mount point and completes the response.
If QGC reports that the list has no mount points, check the server address and login, then browse again.

Each entry shows the details the caster provides, including carrier frequencies, navigation systems, bit rate, login and position requirements, and message IDs with intervals in seconds.
QGC warns about incompatible formats and unsupported Digest authentication.
You can still select a stream if the listing is out of date.

QGC stops retrying if the caster redirects the request or cannot find the requested stream.
If the stream previously delivered corrections, QGC retries it in case it is temporarily offline.

## Saved casters

Enter a server and mount point, give the profile a name, and select **Save Caster**.
QGC stores up to 20 profiles. Select **Move Up** or **Move Down** to change the order in which QGC tries them.
Reusing a name prompts you to **Confirm Replace** before updating the profile and its credentials in place.
Profiles include the username, password, TLS options, and any certificate pin for that server and port.
Protect your local settings and backups accordingly.

Select a profile to preview its host, port, mount point, and TLS setting.
Disconnect before selecting **Use Caster** to copy the profile into the server and mount point fields.
If QGC cannot use a profile because its certificate pin is damaged, verify the caster and save the profile again with a trusted certificate.
Select **Delete Caster** and then **Confirm Delete** to remove a profile. The current server fields stay unchanged.
Reordering profiles or editing a different profile keeps the current backup connected.
Replacing or deleting the active backup returns QGC to the primary caster, even during a connection attempt.

Enable **Fall back to saved casters** to try the next profile after three consecutive temporary failures without a valid correction.
QGC tries saved profiles in order, then returns to the primary caster. It stays on a working backup and displays its name and mount point.
**Saved Casters** identifies the connected backup even when you select a different profile to preview.
The primary fields stay unchanged. Disconnect and reconnect to try the primary caster again.

When a caster asks QGC to wait before retrying, QGC remembers that delay for up to five minutes.
The delay applies to all profiles that share the same host, port, and TLS mode, including other mount points.
With failover enabled, QGC can try another available caster on the next retry, even on the first such failure.
If all eligible casters are waiting, QGC waits for the earliest retry time.

With failover enabled, select a saved profile to see why QGC would skip it.
The panel also warns when no backup is available.
QGC skips profiles that match the primary connection, incomplete profiles, and profiles that allow a self-signed certificate without a saved pin.
For identical backup connections, QGC uses the first profile in the list. Different accounts and mount points remain separate choices.
To use a self-signed certificate with a backup, connect to that caster first and save the profile again after trusting its certificate.
If the primary caster rejects your login, QGC stops so you can correct it. QGC skips a backup that rejects your login until you update that profile or reconnect.

## GGA position reporting

Network RTK (VRS) casters need the rover position. Select the position QGC reports and how often.
If latitude and longitude are valid but height above mean sea level is unknown, QGroundControl sends the position with an empty altitude field.
When both the ellipsoid height and the height above mean sea level are available, QGroundControl reports their difference as the signed geoid separation.
Otherwise, it leaves the geoid separation field empty.
If a combined GNS report corrects the satellite count for the current position, subsequent GGA reports use that count.
The correction does not extend the lifetime of the position.
The connection can wait for a position without reconnecting. After the first GGA, the caster has two minutes to start sending data.
Once data arrives, the normal 30-second timeout for valid corrections applies.

## NTRIP message filter

Enter comma-separated IDs from 1 to 4095 in **RTCM Message Filter** (for example, `1005,1077,1087`). Leave the field blank to forward all NTRIP messages.

An invalid filter stops NTRIP forwarding until corrected. If no recent messages match, the connection panel lists the IDs the caster is sending.
The counters include all valid incoming messages. Changing the filter does not reconnect or affect local receivers or UDP input.

## UDP RTCM input

- **Enable UDP RTCM input**—receive RTCM corrections over UDP, for example from another app. UDP input is used alongside NTRIP and a local base station, and incoming data is always checked to be valid RTCM.
- **UDP RTCM input port**—port to listen on (default: 13320, range: 1024–65535)

## UDP forwarding

- **Forward corrections over UDP**—forward the stream selected for vehicles to another device or app
- **UDP output address**—destination IP for forwarded data
- **UDP output port**—destination port for forwarded data

If a UDP send fails, **Corrections Status** shows the destination and the system error until a send succeeds or you change the output settings.

## Correction routing

- **Vehicle correction source**—_Highest priority_ sends one fresh stream to vehicles, preferring the local base station, then NTRIP, then UDP, and switches when the preferred stream stops. Selecting a source category uses only that category, without falling back to another. When several UDP senders deliver, QGC stays on the first fresh one.
- **Send corrections to** defaults to _All vehicles_. QGC sends one copy on each eligible primary link. Choose _Active vehicle only_ to follow the active vehicle and pause vehicle output when none is active.

If corrections arrive with no eligible vehicle link, **Corrections Status** warns you. Check the connection and select a vehicle if you chose to target the active vehicle.

Corrections may use up to 80% of a serial link's baud rate, which leaves room for vehicle commands.
If they need more, QGC skips some rounds of satellite observations on that link and always sends the base station's position. **Corrections Status** then names the slowest link and the toolbar GNSS indicator turns orange.
Vehicles still get current corrections, but less often. For the full rate, use a faster link, or a correction stream with fewer messages or a lower rate.
The warning uses the average rate over 10 seconds and the baud rate set for the link. QGC cannot tell when a radio's over-the-air rate is lower, or when a network link is too slow.

QGC broadcasts corrections on each selected link. When you target the active vehicle, **Corrections Status** warns if another vehicle uses that link, even as a backup.
Use separate links if the vehicles need different corrections. The choice of vehicles does not affect UDP forwarding.

Vehicle links and UDP forwarding use the same selected stream.
QGroundControl does not send corrections over links marked **High Latency** in [Communication Links](comm_links.md).
If corrections are arriving but the active vehicle's primary link is marked **High Latency**, **Corrections Status** shows a warning.
Other vehicles on regular links and UDP forwarding are unaffected. Corrections resume for the active vehicle when it switches to a regular link.
