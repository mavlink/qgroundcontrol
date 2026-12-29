# ADSB Server

Configure a connection to an ADS-B SBS-format server to display nearby aircraft traffic on the Fly View map.

- **Connect to ADSB SBS server** — enable or disable the connection (default: off)
- **Host address** — IP address or hostname of the ADS-B server (default: `127.0.0.1`)
- **Server port** — TCP port of the ADS-B server (default: `30003`)

When enabled, QGC connects to the specified server and displays received ADS-B aircraft positions as traffic icons on the map.
Altitudes that the server marks as heights above the WGS84 ellipsoid are converted to altitudes above sea level.
