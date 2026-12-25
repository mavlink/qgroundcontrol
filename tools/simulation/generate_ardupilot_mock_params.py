#!/usr/bin/env python3
"""
Build an ArduPilot release's SITL and save its parameters in the format MockLink loads.

Clones the release tag from a local ArduPilot checkout, builds the vehicle's SITL binary, starts it
with the defaults sim_vehicle.py uses for the vehicle's default frame, downloads its parameters
over MAVLink FTP as QGC does, and writes them in QGC's parameter file format. From 4.3, ArduPilot
also sends each parameter's default, which goes in a sixth column.

Usage:
    ./generate_ardupilot_mock_params.py Copter-4.5.7 --ardupilot ~/ardupilot \\
        --output src/Comms/MockLink/APM/Copter.4.5.params

Releases such as 4.2 do not build with Python 3.12 or GCC 13, so every build runs on Python 3.10
through uv, and a g++ wrapper includes <cstdint> in every C++ source and turns warnings off, since
the SITL board makes some of them errors after any CXXFLAGS.

Requirements:
    python3 tools/setup/install_python.py simulation
"""

from __future__ import annotations

import argparse
import ast
import logging
import os
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path
from typing import cast

try:
    from pymavlink import mavutil
    from pymavlink.dialects.v20 import ardupilotmega as mavlink
    from pymavlink.mavftp import MAVFTP
except ImportError:
    print("Error: pymavlink not installed")
    print("Install with: python3 tools/setup/install_python.py simulation")
    sys.exit(1)


@dataclass(frozen=True)
class Vehicle:
    vehicleinfo_key: str  # Vehicle key in Tools/autotest/pysim/vehicleinfo.py
    vehicle_class: str  # QGCMAVLink::vehicleClassToCanonicalString(), for the file header


# Release tag prefix to vehicle. ArduSub tags were renamed from ArduSub- to Sub- in 4.7.
VEHICLES = {
    "Copter": Vehicle("ArduCopter", "Multi-Rotor"),
    "Plane": Vehicle("ArduPlane", "Fixed Wing"),
    "Rover": Vehicle("Rover", "Rover-Boat"),
    "ArduSub": Vehicle("ArduSub", "Sub"),
    "Sub": Vehicle("ArduSub", "Sub"),
}

# waf records the Python that configured the build, so the build needs a lasting environment
BUILD_PYTHON_VERSION = "3.10"
BUILD_PACKAGES = [
    "empy==3.3.4",
    "future",
    "lxml",
    "pexpect",
    # The 4.2 DroneCAN DSDL compiler imports pkg_resources
    "setuptools<70",
]

# A SITL instance well away from the default 0, so a SITL already running for QGC keeps its ports
SITL_INSTANCE = 9
SITL_PORT = 5760 + 10 * SITL_INSTANCE

PARAM_TYPE_REAL32 = 9
# param.pck types (AP_PARAM_INT8, _INT16, _INT32, _FLOAT) to MAV_PARAM_TYPE
PARAM_TYPES = {1: 2, 2: 4, 3: 6, 4: PARAM_TYPE_REAL32}

# ArduPilot ignores query options it does not know, so releases before 4.3 send no defaults
PARAM_FILE = "@PARAM/param.pck?withdefaults=1"

# ArduPilot adds some parameters and stores the sensor IDs after it starts answering, so dump only
# once it has run a while and two dumps in a row have the same parameters
SETTLE_SECONDS = 10
STABLE_DUMP_ATTEMPTS = 5


@dataclass(frozen=True)
class Param:
    value: float
    param_type: int  # MAV_PARAM_TYPE
    default: float | None = None


@dataclass(frozen=True)
class Frame:
    waf_target: str
    model: str
    defaults: list[str]  # Relative to Tools/autotest


def vehicle_for_tag(tag: str) -> Vehicle:
    prefix, _, version = tag.partition("-")
    if prefix not in VEHICLES or not version:
        raise ValueError(f"{tag} is not a vehicle release tag such as Copter-4.5.7")
    return VEHICLES[prefix]


def default_frame(vehicleinfo_source: str, vehicle: Vehicle) -> Frame:
    """The default frame's build target, SITL model and defaults files, read without running the file."""
    for node in ast.walk(ast.parse(vehicleinfo_source)):
        if (
            isinstance(node, ast.Assign)
            and isinstance(node.targets[0], ast.Attribute)
            and node.targets[0].attr == "options"
        ):
            options = ast.literal_eval(node.value)[vehicle.vehicleinfo_key]
            break
    else:
        raise ValueError("vehicleinfo.py has no options table")
    name = options["default_frame"]
    frame = options["frames"][name]
    defaults = frame["default_params_filename"]
    return Frame(
        waf_target=frame["waf_target"],
        model=frame.get("model", name),
        defaults=[defaults] if isinstance(defaults, str) else list(defaults),
    )


def format_value(value: float, param_type: int) -> str:
    # QGC writes REAL32 parameters at full double precision and integers without a fraction
    if param_type == PARAM_TYPE_REAL32:
        return f"{value:.18f}"
    return str(round(value))


def format_params(params: dict[str, Param], vehicle: Vehicle, version: str, git_hash: str) -> str:
    with_defaults = any(param.default is not None for param in params.values())
    lines = [
        "# Onboard parameters for Vehicle 1",
        "#",
        "# Stack: ArduPilot",
        f"# Vehicle: {vehicle.vehicle_class}",
        f"# Version: {version}",
        f"# Git Revision: {git_hash}",
        "#",
        "# Vehicle-Id Component-Id Name Value Type" + (" Default" if with_defaults else ""),
    ]
    for name in sorted(params):
        param = params[name]
        fields = [
            "1",
            "1",
            name,
            format_value(param.value, param.param_type),
            str(param.param_type),
        ]
        if with_defaults:
            default = param.value if param.default is None else param.default
            fields.append(format_value(default, param.param_type))
        lines.append("\t".join(fields))
    return "\n".join(lines) + "\n"


# (name, value, param.pck type) as pymavlink's ParamData lists them
PckParams = list[tuple[bytes, float, int]]


def params_from_pck(params: PckParams, defaults: PckParams | None) -> dict[str, Param]:
    default_values = {name: value for name, value, _ in defaults or []}
    return {
        name.decode(): Param(value, PARAM_TYPES[ptype], default_values.get(name))
        for name, value, ptype in params
    }


def checkout(ardupilot: Path, tag: str, workdir: Path) -> Path:
    source = workdir / tag
    if not source.is_dir():
        subprocess.run(
            ["git", "clone", "--shared", "--no-checkout", str(ardupilot), str(source)], check=True
        )
        subprocess.run(["git", "-C", str(source), "checkout", "--quiet", tag], check=True)
        subprocess.run(
            [
                "git",
                "-C",
                str(source),
                "submodule",
                "update",
                "--init",
                "--recursive",
                "--jobs",
                "8",
            ],
            check=True,
        )
    return source


def real_gxx() -> str:
    """g++ itself, not a ccache link: ccache would find the wrapper as the next g++ on PATH and loop."""
    for directory in os.environ.get("PATH", "").split(os.pathsep):
        candidate = Path(directory) / "g++"
        if candidate.is_file() and candidate.resolve().name != "ccache":
            return str(candidate)
    raise RuntimeError("g++ not found")


def build(source: Path, frame: Frame, workdir: Path) -> Path:
    venv = workdir / "venv"
    if not venv.is_dir():
        subprocess.run(
            ["uv", "venv", "--quiet", "--python", BUILD_PYTHON_VERSION, str(venv)], check=True
        )
        subprocess.run(
            [
                "uv",
                "pip",
                "install",
                "--quiet",
                "--python",
                str(venv / "bin" / "python"),
                *BUILD_PACKAGES,
            ],
            check=True,
        )
    compiler = workdir / "compiler"
    compiler.mkdir(exist_ok=True)
    # waf checks the compiler by preprocessing C, which has no <cstdint>
    header = compiler / "cstdint_for_cxx.h"
    header.write_text("#ifdef __cplusplus\n#include <cstdint>\n#endif\n", encoding="utf-8")
    wrapper = compiler / "g++"
    wrapper.write_text(
        f'#!/bin/sh\nexec {real_gxx()} -include {header} "$@" -w\n', encoding="utf-8"
    )
    wrapper.chmod(0o755)
    path = os.pathsep.join([str(compiler), str(venv / "bin"), os.environ.get("PATH", "")])
    env = {**os.environ, "PATH": path}
    for command in (["configure", "--board", "sitl"], ["build", "--target", frame.waf_target]):
        subprocess.run(
            [str(venv / "bin" / "python"), "./waf", *command], cwd=source, check=True, env=env
        )
    return source / "build" / "sitl" / frame.waf_target


def _connect(process: subprocess.Popen, timeout: float) -> mavutil.mavfile:
    deadline = time.monotonic() + timeout
    while True:
        if process.poll() is not None:
            raise RuntimeError(f"SITL exited with {process.returncode}")
        try:
            return mavutil.mavlink_connection(f"tcp:127.0.0.1:{SITL_PORT}", source_system=255)
        except OSError:
            if time.monotonic() > deadline:
                raise
            time.sleep(0.5)


def _version(connection: mavutil.mavfile) -> str:
    connection.mav.command_long_send(
        connection.target_system,
        connection.target_component,
        mavlink.MAV_CMD_REQUEST_AUTOPILOT_CAPABILITIES,
        0,
        1,
        0,
        0,
        0,
        0,
        0,
        0,
    )
    message = connection.recv_match(type="AUTOPILOT_VERSION", blocking=True, timeout=10)
    if message is None:
        raise RuntimeError("SITL did not send AUTOPILOT_VERSION")
    version = message.flight_sw_version
    return f"{version >> 24 & 0xFF}.{version >> 16 & 0xFF}.{version >> 8 & 0xFF}"


def _params(connection: mavutil.mavfile, timeout: float) -> dict[str, Param]:
    ftp = MAVFTP(connection, connection.target_system, connection.target_component)
    downloaded: list[bytes] = []

    def store(file) -> None:
        if file is not None:
            downloaded.append(file.read())

    ftp.cmd_get([PARAM_FILE], callback=store)
    ftp.process_ftp_reply("OpenFileRO", timeout=timeout)
    if not downloaded:
        raise RuntimeError(f"Downloading {PARAM_FILE} failed")
    data = MAVFTP.ftp_param_decode(downloaded[0])
    if data is None:
        raise RuntimeError(f"{PARAM_FILE} could not be decoded")
    # pymavlink annotates the param.pck type codes as type, though they are ints
    return params_from_pck(cast("PckParams", data.params), cast("PckParams | None", data.defaults))


def _read_for(connection: mavutil.mavfile, seconds: float) -> None:
    """Keep reading like a GCS: ArduPilot stops answering requests while its link is backed up."""
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        connection.recv_match(blocking=True, timeout=end - time.monotonic())


def _stable_params(connection: mavutil.mavfile, timeout: float) -> dict[str, Param]:
    _read_for(connection, SETTLE_SECONDS)
    params = _params(connection, timeout)
    changed: list[str] = []
    for _ in range(STABLE_DUMP_ATTEMPTS):
        _read_for(connection, SETTLE_SECONDS / 2)
        previous, params = params, _params(connection, timeout)
        changed = sorted(params.keys() ^ previous.keys())
        if not changed:
            return params
    raise RuntimeError(
        f"Parameters still changing after {STABLE_DUMP_ATTEMPTS + 1} dumps: {changed}"
    )


def dump(source: Path, binary: Path, frame: Frame, timeout: float) -> tuple[dict[str, Param], str]:
    autotest = source / "Tools" / "autotest"
    with tempfile.TemporaryDirectory(prefix="ardupilot-params-") as workdir:
        # Built with a newer GCC than the release was, some old vehicles trap a floating point
        # exception soon after a client connects; this debugging aid only aborts SITL
        no_float_traps = Path(workdir) / "no_float_traps.parm"
        no_float_traps.write_text("SIM_FLOAT_EXCEPT 0\n", encoding="utf-8")
        defaults = ",".join(
            [*(str(autotest / path) for path in frame.defaults), str(no_float_traps)]
        )
        process = subprocess.Popen(
            [
                str(binary),
                "-S",
                "-I",
                str(SITL_INSTANCE),
                "--model",
                frame.model,
                "--speedup",
                "1",
                "--defaults",
                defaults,
            ],
            cwd=workdir,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )
        try:
            connection = _connect(process, timeout)
            if connection.wait_heartbeat(timeout=timeout) is None:
                raise RuntimeError("SITL sent no HEARTBEAT")
            # The first HEARTBEAT can come from a simulated peripheral rather than the autopilot
            connection.target_component = mavlink.MAV_COMP_ID_AUTOPILOT1
            version = _version(connection)
            params = _stable_params(connection, timeout)
            connection.close()
        finally:
            process.kill()
            process.wait()
    return params, version


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("tag", help="ArduPilot release tag, such as Copter-4.5.7 or ArduSub-4.5.7")
    parser.add_argument(
        "--ardupilot", type=Path, required=True, help="Local ArduPilot checkout with the tag"
    )
    parser.add_argument("--output", type=Path, required=True, help="Parameter file to write")
    parser.add_argument(
        "--workdir",
        type=Path,
        help="Directory for the clone and build, kept for the next run (default: a temporary directory)",
    )
    parser.add_argument("--timeout", type=float, default=60, help="Seconds to wait for SITL")
    args = parser.parse_args(argv)
    # ArduPilot advertises a fixed size for the generated param.pck, which MAVFTP warns about
    logging.getLogger().setLevel(logging.ERROR)
    try:
        vehicle = vehicle_for_tag(args.tag)
        with tempfile.TemporaryDirectory(prefix="ardupilot-build-") as temporary:
            workdir = (args.workdir or Path(temporary)).resolve()
            workdir.mkdir(parents=True, exist_ok=True)
            source = checkout(args.ardupilot.resolve(), args.tag, workdir)
            vehicleinfo = source / "Tools" / "autotest" / "pysim" / "vehicleinfo.py"
            frame = default_frame(vehicleinfo.read_text(encoding="utf-8"), vehicle)
            binary = build(source, frame, workdir)
            params, version = dump(source, binary, frame, args.timeout)
            git_hash = subprocess.run(
                ["git", "-C", str(source), "rev-parse", "--short=10", "HEAD"],
                check=True,
                capture_output=True,
                text=True,
            ).stdout.strip()
        args.output.write_text(format_params(params, vehicle, version, git_hash), encoding="utf-8")
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        print(f"Generating parameters failed: {error}", file=sys.stderr)
        return 1
    print(f"Wrote {len(params)} parameters from ArduPilot {version} to {args.output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
