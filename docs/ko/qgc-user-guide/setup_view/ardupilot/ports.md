# Ports (ArduPilot)

The Ports page sets what each serial port is used for: one row per `SERIALn` port.

Each row shows the port's protocol (`SERIALn_PROTOCOL`), such as MAVLink, GPS or RC input, and its baud rate (`SERIALn_BAUD`).
ArduPilot stores most baud rates as a short code (`115` is 115200 baud), but takes a value over 2000 as the exact rate.
A port set to an exact rate shows the matching rate from the list, or the number itself with a note when no code matches.
Choosing a rate from the list stores its short code.
Ports in use also show their options (`SERIALn_OPTIONS`), such as inverting or swapping the RX and TX pins.
Serial 0 is the USB port on most boards and has no options.

Which serial port is which connector depends on the flight controller; see its hardware documentation.
Port changes apply after the vehicle reboots.
Select **In Use** to hide the ports whose protocol is _None_.
