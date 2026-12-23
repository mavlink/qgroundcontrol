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

Point at a chart, or tap it, to see the values of that time in all charts. A line breaks while the receiver is
disconnected, silent or does not report the value.

If you use a separate position receiver, choose which of the two to show under **Receiver**. **Clear** starts the charts
again. _QGroundControl_ keeps the history in memory, without positions, and clears it when you connect a different receiver
or close the app.

## Recordings

**Record receiver data** saves everything the receiver sends to a file, as described in
[Connection details](../settings_view/gnss_receiver.md#connection-details). The recordings in the _Logs_ folder are listed
newest first. A recording shows where the receiver was.
