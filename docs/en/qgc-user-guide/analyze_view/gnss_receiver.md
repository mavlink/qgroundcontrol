# GNSS Receiver (Analyze View)

The GNSS Receiver page (**Analyze > GNSS Receiver**) shows how the ground station's
[GNSS receiver](../settings_view/gnss_receiver.md) has performed over the last 5, 10 or 30 minutes. It does not need a
vehicle, and does not show the vehicle's own GNSS receiver.

The charts share one time axis, so that you can see what happened together, such as corrections stopping before an RTK fix
was lost:

- **Receiver Fix** — the type of fix. A taller bar is a better fix, and red is no fix.
- **Horizontal accuracy** — the receiver's own estimate, on a logarithmic scale. It stays empty for a receiver that does not report one.
- **Satellites used** — how many satellites the fix uses.
- **Mean signal of the satellites used** — a drop can mean an obstructed antenna or interference.
- **Corrections selected for vehicles** — the data rate of the [RTK corrections](../settings_view/ntrip_rtk.md), from any
  source. It drops to zero when they stop.

Point at a chart, or tap it, to see the values of that time in all charts. Tap the marked time again to return to the
latest values. A line breaks while the receiver is disconnected, silent or does not report the value.

If you use a separate position receiver, choose which of the two to show under **Receiver**. **Clear** starts the charts
again. _QGroundControl_ keeps the history in memory, without positions, and clears it when you connect a different receiver
or close the app.

## Satellites

**Used / In view** shows how many satellites the receiver uses for its fix and how many it sees in each constellation.
When the receiver supplies details, the charts below show each satellite.

Select a constellation count to show that system in both charts. Select it again to show all systems.
The checkbox below the constellation counts limits the charts to satellites the receiver confirms it used in the fix.
The match count shows how many satellites meet the filters out of all satellites with reported details.
The charts show the first 128 matches. Filtering leaves the receiver and constellation totals unchanged.

- The sky plot shows north at the top and east on the right. The outer circle is the horizon, the inner rings mark 30° and 60° elevation, and the center is directly overhead.
- Each bar shows the strongest reported signal for that satellite in dB-Hz. The signal list includes satellites below the horizon and those without a reported direction. The sky plot omits both.
- Filled symbols mark satellites used in the fix. Hollow circles mark unused satellites. A square marker and a question mark after the satellite code indicate unknown usage.
- Select a bar or sky marker to see the satellite's constellation, number, signal, azimuth, elevation, and use. Select it again to clear the selection.
- Press **Tab** to reach the signal bars. Use the arrow keys to move between bars and **Enter** or **Space** to select a satellite or clear its selection.

## Recordings

**Record receiver data** saves everything the receiver sends to a file, as described in
[Connection details](../settings_view/gnss_receiver.md#connection-details). The recordings in the _Logs_ folder are listed
newest first. A recording shows where the receiver was.
