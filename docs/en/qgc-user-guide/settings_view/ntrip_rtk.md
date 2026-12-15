# RTK Corrections

Configure where RTK corrections come from and how they reach vehicles: the built-in NTRIP client, a local base station, or RTCM received over UDP.

## Corrections Status

Shows the selected correction stream and its data rate, whether it comes from a local receiver, NTRIP or UDP.
**Message Types** lists each routed RTCM message ID and count. Once enough messages arrive, it also shows the recent rate (for example, `5 Hz` or `every 10 s`).
If a message type stops arriving, its count remains but its rate disappears. Counts reset when the stream changes or goes five seconds without corrections.
The NTRIP panel counts incoming messages separately, before filtering.

**Constellations** lists satellite systems with observations in the selected stream during the last 30 seconds.
For RTCM multiple signal messages (MSM), each number counts satellites with signals in the latest observation epoch. Older observations show the system name alone.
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

**Base latitude** and **Base longitude** appear when the selected stream delivers a valid RTCM 1005 or 1006 message.
**Base distance from GCS** uses the current ground station position and your configured distance units.
The base position and distance clear when the stream changes or goes stale.
The toolbar GNSS indicator also offers **Connect** once an NTRIP server is configured.

## NTRIP Connection

Shows the NTRIP connection state with message and byte counters, the age of the last correction, and a Connect/Disconnect button.

## NTRIP Server

- **Host address** — NTRIP caster hostname or IP
- **Server port** — NTRIP caster port (default: 2101)
- **Username** — NTRIP account username
- **Password** — NTRIP account password (with show/hide toggle)
- **Use TLS encryption** — connect with TLS 1.2 or later
- **Accept self-signed TLS certificates** — accept a caster whose certificate is self-signed. The first successful connection records that certificate; a later connection that presents a different one fails, reporting that the caster's certificate changed. Turning the option off forgets the recorded certificate. Certificates signed by a trusted authority are never recorded.

QGC starts with NTRIP v2. If the caster closes the connection without answering, QGC tries once with a v1 request using the same TLS and login settings.
QGC remembers the last 16 casters that accepted v1 across restarts, for both browsing and streaming.
If a caster refuses a v1 request, the next connection starts with v2 again.

## NTRIP Mountpoint

- **Mount Point** — the NTRIP mountpoint to connect to
- **Browse** — fetch the caster’s mountpoints. Enter part of a name or description to filter the list.

QGC sorts mountpoints by distance from the active vehicle, or from the ground station when the vehicle position is unavailable.
Without either position, QGC keeps the caster’s order.
Each entry shows the details the caster provides, including carrier frequencies, navigation systems, bitrate, login and position requirements, and message IDs with intervals in seconds.
QGC warns about incompatible formats and unsupported Digest authentication. You can still select a mountpoint if the caster’s listing is out of date.

QGroundControl stops retrying if the caster redirects the request or cannot find the mountpoint.
If the mountpoint previously delivered corrections, QGroundControl retries it in case it is temporarily offline.

## Saved Casters

Enter a server and mountpoint, give the profile a name, and select **Save Caster**.
QGC stores up to 20 profiles in the order you first saved them. Reusing a name updates the profile in place.
Profiles include the login, password, TLS options and any certificate trusted for that server and port. Protect your local settings and backups accordingly.

Disconnect before selecting **Use Caster** to copy a profile into the server and mountpoint fields.
**Delete Caster** removes the profile and leaves the current fields unchanged.

Enable **Fall back to saved casters** to try the next profile after three consecutive temporary failures without a valid correction.
QGC tries saved profiles in order, then returns to the primary caster. It stays on a working backup and displays its name and mountpoint.
The primary fields stay unchanged. Disconnect and reconnect to try the primary caster again.

QGC skips incomplete profiles and profiles that allow a self-signed certificate without a saved pin.
To use such a caster as a backup, connect to it first and save the profile again after trusting its certificate.
If the primary caster rejects your login, QGC stops so you can correct it. A backup that rejects your login is skipped for the rest of the session.

## GGA Position Reporting

Network RTK (VRS) casters need the rover position. Select the position QGC reports and how often.
If latitude and longitude are valid but height above mean sea level is unknown, QGroundControl sends the position with an empty altitude field.
The connection can wait for a position without reconnecting. After the first GGA, the caster has two minutes to start sending data.
Once data arrives, the normal 30-second timeout for valid corrections applies.

## NTRIP Message Filter

- **RTCM Message Filter** — enter comma-separated IDs from 1 to 4095 (for example, `1005,1077,1087`), or leave blank to forward all NTRIP messages.

An invalid filter stops NTRIP forwarding until corrected. If no recent messages match, the connection panel lists the IDs the caster is sending.
The counters include all valid incoming messages. Changing the filter does not reconnect or affect local receivers or UDP input.

## UDP RTCM Input

- **Enable UDP RTCM input** — receive RTCM corrections over UDP, for example from another application. UDP input is used alongside NTRIP and a local base station, and incoming data is always checked to be valid RTCM.
- **UDP RTCM input port** — port to listen on (default: 13320, range: 1024–65535)

## UDP Forwarding

- **Forward corrections over UDP** — forward the stream selected for vehicles to another device or application
- **UDP output address** — destination IP for forwarded data
- **UDP output port** — destination port for forwarded data

If a UDP send fails, **Corrections Status** shows the destination and the system error until a send succeeds or you change the output settings.

## Correction Routing

- **Vehicle correction source** — _Highest priority_ sends one fresh stream to vehicles, preferring the local base station, then NTRIP, then UDP, and switches when the preferred stream stops. Selecting a source category uses only that category, without falling back to another. When several UDP senders deliver, QGC stays on the first fresh one.
- **Send corrections to** defaults to _All vehicles_. QGC sends one copy on each eligible primary link. Choose _Active vehicle only_ to follow the active vehicle and pause vehicle output when none is active.

If corrections arrive with no eligible vehicle link, **Corrections Status** warns you. Check the connection and select a vehicle if you chose to target the active vehicle.

QGC broadcasts corrections on each selected link. When you target the active vehicle, **Corrections Status** warns if another vehicle uses that link, even as a backup.
Use separate links if the vehicles need different corrections. The choice of vehicles does not affect UDP forwarding.

Vehicle links and UDP forwarding use the same selected stream.
QGroundControl does not send corrections over links marked **High Latency** in [Communication Links](comm_links.md).
If corrections are arriving but the active vehicle's primary link is marked **High Latency**, **Corrections Status** shows a warning.
Other vehicles on regular links and UDP forwarding are unaffected. Corrections resume for the active vehicle when it switches to a regular link.
