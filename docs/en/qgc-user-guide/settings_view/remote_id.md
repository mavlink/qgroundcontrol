# Remote ID

Configure drone Remote ID broadcast settings to comply with FAA or EU regulations.

## Region

- **Region of operation** — FAA or EU (controls which fields are shown)

## Basic ID

- **Broadcast** — enable Basic ID broadcasting
- **Basic ID Type** — None / Serial Number / CAA Registration / UTM (USS) Assigned / Specific Session
- **UA type** — aircraft type classification (Helicopter/Multirotor, Airplane, Gyroplane, VTOL, Airship, Glider, etc.)
- **Basic ID** — the identification string (max 20 characters)

## Operator ID

- **Broadcast** — enable Operator ID broadcasting. Can only be changed in the FAA region; in the EU region a valid Operator ID is always broadcast.
- **Operator ID type** — CAA
- **Operator ID** — your operator registration number
  - FAA: max 20 characters.
  - EU: enter the full 19 or 20 character ID, including the 3 secret characters. _QGroundControl_ uses them to check the ID, then stores and broadcasts only the 16 character public part.

## Self ID

- **Broadcast** — enable Self ID broadcasting
- **Broadcast Message** — Flight Purpose / Emergency / Extended Status
- **Flight Purpose** / **Extended Status** / **Emergency Text** — message strings (max 23 characters).
  **Emergency Text** is also broadcast while an [emergency is declared](../fly_view/fly_view_toolbar.md#remote-id), even if **Broadcast** is off.

## Ground Station Location

- **Location Type** — Live GNSS / Fixed coordinates. The FAA region requires Live GNSS.
- **Latitude/Longitude/Altitude** — manual coordinates, shown when the type is Fixed.
  The altitude is above the WGS84 ellipsoid, which can differ from the altitude above sea level by tens of meters.
- With Live GNSS, the section shows the ground station position source in use, its status, and the current latitude, longitude and horizontal accuracy.
  The position source is selected in the [GNSS Receiver](gnss_receiver.md#gcs_position) settings, where an external NMEA GPS device is also connected as a passive receiver.
  If that source gives only an altitude above sea level, _QGroundControl_ converts it to the height above the WGS84 ellipsoid that Remote ID uses.
- If a connected vehicle has no operator location that meets the region's rules, the section says why.

## EU Vehicle Info (EU region only)

- **Classification Type** — Undeclared / EU
- **Category** — Undeclared / Open / Specific / Certified
- **Class** — EU drone class designation
