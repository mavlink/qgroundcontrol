# QGC Simulation Tools

Test QGroundControl without a vehicle. Run commands from the repository root; `--help` lists every option.

| Tool | Use | Needs |
| --- | --- | --- |
| [`mock_vehicle.py`](#mock-vehicle) | UI testing; no flight dynamics or missions | pymavlink |
| [`run_arducopter_sitl.py`](#arducopter-sitl) | Full simulation: missions, geofences, all commands | Docker, or an ArduPilot build |
| [`fly_plan.py`](#fly-a-plan) | Fly a `.plan` in ArduPilot or PX4 SITL and record the result | pymavlink, a SITL |
| [`generate_ardupilot_mock_params.py`](#ardupilot-parameters-for-mocklink) | MockLink parameter sets from a release | ArduPilot checkout and build prerequisites, pymavlink |
| [`rc_transmitter.py`](#virtual-rc-transmitter) | RC transmitter for PX4 SITL | pymavlink, PX4 SITL |
| [`mock_ntrip_caster.py`](#mock-ntrip-caster) | NTRIP/RTK client testing | Standard library only |
| [`mock_gnss_receiver.py`](#mock-gnss-receiver) | A ground station receiver with a chosen fix, or a replayed recording | Standard library only |
| [`rtk_loopback.py`](#rtk-loopback) | A real RTK fix without a base station | u-blox F9 receiver on USB; Linux or macOS |

Install pymavlink, then activate `tools/.venv`:

```bash
uv run --frozen --project tools python tools/setup/install_python.py simulation
```

## Mock Vehicle

Sends telemetry and handles arming, mode changes, and basic parameters.

```bash
python tools/simulation/mock_vehicle.py                                 # UDP 14550; QGC auto-connects
python tools/simulation/mock_vehicle.py --system-id 2 --port 14551      # A second vehicle
python tools/simulation/mock_vehicle.py --tcp --port 5760               # Listen; add a TCP comm link in QGC
```

`MOCK_VEHICLE_LAT`, `_LON`, and `_ALT` set the initial position (or `--lat`, `--lon`, `--alt`).

## ArduCopter SITL

```bash
python tools/simulation/run_arducopter_sitl.py                  # Docker; first run builds the image (~10-15 min)
python tools/simulation/run_arducopter_sitl.py --with-latency   # Herelink-like latency (Docker only)
```

In QGC, add a TCP comm link (**Application Settings → Comm Links → Add**) to `localhost:5760`.

- The container is `arducopter-sitl` (`--name`); use `docker logs -f`, `docker stop`, and `docker rm` on it.
- The launcher replaces only containers it labelled. Remove one made by the old shell launcher yourself.
- The image is built from the third-party `radarku/ardupilot-sitl-docker` Dockerfile at a pinned commit
  (`BUILD_CONTEXT`). An existing `ardupilot-sitl-4.5.6` image is reused; `docker rmi ardupilot-sitl-4.5.6`
  rebuilds after the pin changes.

### Without Docker

`--native` runs a SITL build from an ArduPilot checkout with the same vehicle, home, and parameters.

```bash
git clone --recurse-submodules https://github.com/ArduPilot/ardupilot.git ~/ardupilot
cd ~/ardupilot
Tools/environment_install/install-prereqs-ubuntu.sh -y
./waf configure --board sitl
./waf copter

# From the QGC repository root; Ctrl+C stops it
python tools/simulation/run_arducopter_sitl.py --native ~/ardupilot
```

Without root, skip the prerequisite script and install `empy==3.3.4 future lxml pexpect ptyprocess dronecan`
in a virtual environment.

SITL runs in the foreground in a new temporary directory (log and parameters) and **listens on all
interfaces**: QGC on TCP 5760, with 5762 and 5763 spare for tools such as `fly_plan.py`.

## PX4 SITL (SIH)

PX4's simulation-in-hardware model needs no Gazebo:

```bash
git clone --recursive https://github.com/PX4/PX4-Autopilot.git ~/PX4-Autopilot
cd ~/PX4-Autopilot
make px4_sitl sihsim_quadx
```

QGC connects on UDP 14550; other tools use the offboard link on UDP 14540. `PX4_SIM_SPEED_FACTOR` runs faster
than real time, and `PX4_HOME_LAT`, `_LON`, `_ALT` set the start, such as a plan's home position:

```bash
PX4_SIM_SPEED_FACTOR=5 PX4_HOME_LAT=47.6335 PX4_HOME_LON=-122.0898 PX4_HOME_ALT=0 \
    make px4_sitl sihsim_quadx
```

## Fly a Plan

Checks mission generation against a real autopilot: uploads a saved `.plan`, flies it in AUTO, and writes the
track and image positions to `flight.json` (`--output`), plus an SVG plot with `--svg`.

```bash
# ArduPilot: a spare port, so QGC stays connected
python tools/simulation/fly_plan.py survey.plan --connect tcp:127.0.0.1:5762 --svg flight.svg
# PX4: the offboard link
python tools/simulation/fly_plan.py survey.plan --connect udpin:0.0.0.0:14540 --svg flight.svg
```

- Structure scans and landing patterns don't save their mission items; upload those from QGC.
- ArduPilot takes off in GUIDED first (`--takeoff-alt`, default 10 m), since it doesn't arm in AUTO by default.
- The vehicle returns to launch afterwards unless `--no-rtl`. Exit code 1 means the mission didn't finish
  within `--timeout` (default 1800 s).
- Images are reported only with a camera configured:
  - ArduPilot: `CAM1_TYPE 1`, then reboot.
  - PX4: `TRIG_MODE 4` and `TRIG_INTERFACE 3`, then restart or `camera_trigger start`.

## Virtual RC Transmitter

PX4 SITL has no RC receiver. This serves a web page at <http://localhost:8080> with 18 channel sliders, sent as
`RC_CHANNELS_OVERRIDE`, which PX4 treats as receiver input. QGC stays connected on its own link.

```bash
python tools/simulation/rc_transmitter.py                                       # Local SITL, UDP 14540
python tools/simulation/rc_transmitter.py --connect udpout:10.211.55.7:14580    # SITL in a VM or elsewhere
```

PX4 SITL reads only MAVLink joystick input by default. Switch it to RC and map the sticks:

```text
param set COM_RC_IN_MODE 0
param set RC_CHAN_CNT 8
param set RC_MAP_ROLL 1
param set RC_MAP_PITCH 2
param set RC_MAP_THROTTLE 3
param set RC_MAP_YAW 4
```

**Stopped** pauses sending to test the RC loss failsafe. PX4 declares RC lost after `COM_RC_LOSS_T` (0.5 s),
so keep `--rate` (default 20 Hz) well above that.

## Mock NTRIP Caster

Serves a source table and RTCM3 1005/1077 frames for testing RTK corrections.

```bash
python tools/simulation/mock_ntrip_caster.py                  # 127.0.0.1:2101
python tools/simulation/mock_ntrip_caster.py --host 0.0.0.0   # Accept LAN connections
```

In QGC, open **Application Settings → RTK Corrections → NTRIP Server**, set `127.0.0.1`, port `2101`, mount
point `MOCK1`, and enable **Connect to NTRIP server**.

`MOCK1` and `MOCK2` stream data. `MOCK_AUTH` is listed as needing auth, but auth is enforced only with
`--auth USER:PASS`, and then on every request. `--error` injects bad CRCs, drops, or HTTP 401/500.

## Mock GNSS Receiver

Serves NMEA over TCP with a chosen fix. QGC can average its position for a base site, but cannot configure it as a base.

```bash
python tools/simulation/mock_gnss_receiver.py               # RTK fixed, 127.0.0.1:2102
python tools/simulation/mock_gnss_receiver.py --fix float   # Or none, 3d, dgps
python tools/simulation/mock_gnss_receiver.py --heading 90  # A dual-antenna receiver facing east
python tools/simulation/mock_gnss_receiver.py --replay GNSS-20260102-030405-000.gnss
```

`--replay` sends a recording from **Record receiver data** in QGC, at the pace of its UBX NAV-PVT or NMEA times.

In QGC, open **Application Settings → GNSS Receiver**, set **Receiver role** to **Passive** and
**Receiver connection** to **TCP** with host `127.0.0.1` and port `2102`.

## RTK Loopback

Sends a u-blox receiver's own measurements back to it as NTRIP corrections, which gives it an RTK fixed solution
within seconds, even indoors with a weak signal. Use it to test NTRIP, averaging a base site, and starting a base.

```bash
python tools/simulation/rtk_loopback.py /dev/ttyACM0
```

Connect QGC to the receiver as for the [mock GNSS receiver](#mock-gnss-receiver), and to NTRIP server `127.0.0.1`,
port `2101`, mount point `LOOPBACK`.

- The fix says nothing about accuracy: the base position is only the receiver's position when the script started.
- Only one program can use the serial port, so switch QGC to TCP before starting the script.
- Once QGC sets the receiver up as a base, the loop stops. Restart the script to use it again.
- Only the receiver's RAM is changed; unplug it to restore its settings.

## ArduPilot Parameters for MockLink

Saves a release's SITL parameters in MockLink's format. MockLink serves the newest set no newer than the
firmware version it reports (`MockLink::apmParamFile()`), so tests can check version-specific parameter names.

```bash
uv run --project tools --group simulation python tools/simulation/generate_ardupilot_mock_params.py \
    Copter-4.5.7 --ardupilot ~/ardupilot --output src/Comms/MockLink/APM/Copter.4.5.params
```

- Run `git fetch --tags` in the ArduPilot checkout first; the script clones the tag from it.
- `--workdir` keeps the clone and build for the next run.
- SITL runs as instance 9 (TCP 5850), so it doesn't disturb one on the default ports.
- Releases from 4.3 get a sixth column with each parameter's default. Calibration offsets still default to 0,
  as on real firmware.
- uv builds on Python 3.10, and the script works around compiler errors in old releases.

| Sets | Releases |
| --- | --- |
| `src/Comms/MockLink/APM/{Copter,Plane,Rover,Sub}.4.5.params` | 4.5.7 (`Sub` is `ArduSub-4.5.7`) |
| `src/Comms/MockLink/APM/{Copter,Plane,Rover}.4.6.params` | 4.6.3 |
| `src/FirmwarePlugin/APM/{Copter,Plane,Rover,Sub}.OfflineEditing.params` | 4.7.3 |

The offline editing files are also the newest MockLink sets. To add a set, generate it, add it to
`mocklink_resources` in `src/Comms/MockLink/CMakeLists.txt` and to the vehicle's table (with its release
version) in `MockLink.cc`, and add a row to `MockLinkTest`.

## Other Simulators

- [ArduPilot SITL](https://ardupilot.org/dev/docs/sitl-simulator-software-in-the-loop.html)
- [PX4 simulation](https://docs.px4.io/main/en/simulation/)
- [Gazebo](https://gazebosim.org/)
