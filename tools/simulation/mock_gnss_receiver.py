#!/usr/bin/env python3
"""
Mock NMEA GNSS receiver for QGroundControl testing

Serves RMC, GGA, and GST over TCP with a chosen fix, and HDT with a chosen heading, or replays what a
receiver sent, for testing a passive or position receiver without hardware. It cannot be configured, so QGroundControl cannot
use it as a base.

Usage:
    ./mock_gnss_receiver.py                 # RTK fixed at 127.0.0.1:2102
    ./mock_gnss_receiver.py --fix float     # RTK float
    ./mock_gnss_receiver.py --heading 90    # A dual-antenna receiver facing east
    ./mock_gnss_receiver.py --replay GNSS-20260102-030405-000.gnss
"""

from __future__ import annotations

import argparse
import logging
import random
import re
import socket
import time
from dataclasses import dataclass
from datetime import UTC, datetime
from pathlib import Path
from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from collections.abc import Iterator

log = logging.getLogger("mock-gnss")

METERS_PER_DEGREE = 111320.0
GEOID_SEPARATION = 48.0

DAY = 86400.0
WEEK = 7 * DAY
# A longer step is a gap in the recording, such as a reconnection, and is not waited for
MAX_STEP = 5.0
# Pace of a recording without times that are understood here
REPLAY_BYTES_PER_SECOND = 5000
# UBX NAV-PVT, or the time of the epoch in the NMEA sentences that carry it
EPOCH = re.compile(
    rb"\xb5\x62\x01\x07\x5c\x00(?P<itow>.{4})"
    rb"|\$G[A-Z](?:RMC|GGA),(?P<h>\d\d)(?P<m>\d\d)(?P<s>\d\d(?:\.\d+)?),",
    re.DOTALL,
)


@dataclass(frozen=True)
class Fix:
    quality: int  # GGA fix quality
    mode: str  # RMC mode indicator
    accuracy: float  # Meters


FIXES = {
    "none": Fix(0, "N", 0.0),
    "3d": Fix(1, "A", 1.5),
    "dgps": Fix(2, "D", 0.6),
    "float": Fix(5, "F", 0.2),
    "fixed": Fix(4, "R", 0.01),
}


def make_sentence(body: str) -> str:
    checksum = 0
    for byte in body.encode("ascii"):
        checksum ^= byte
    return f"${body}*{checksum:02X}\r\n"


def _angle(degrees: float, width: int, hemispheres: str) -> str:
    # Rounded as a whole, so that the minutes cannot reach 60
    whole, minutes = divmod(round(abs(degrees) * 60 * 10**7), 60 * 10**7)
    return f"{whole:0{width}d}{minutes / 10**7:010.7f},{hemispheres[degrees < 0]}"


def make_heading(heading: float) -> str:
    """The heading of a dual-antenna receiver, in degrees from true north."""
    return make_sentence(f"GNHDT,{heading:.2f},T")


def make_epoch(latitude: float, longitude: float, altitude: float, fix: Fix, now: datetime) -> str:
    """One epoch of sentences; the altitude is above the ellipsoid."""
    when = f"{now:%H%M%S}.{now.microsecond // 10000:02d}"
    if not fix.quality:
        return make_sentence(f"GNRMC,{when},V,,,,,,,{now:%d%m%y},,,N") + make_sentence(
            f"GNGGA,{when},,,,,0,00,99.99,,,,,,"
        )
    position = f"{_angle(latitude, 2, 'NS')},{_angle(longitude, 3, 'EW')}"
    age = "1.0,0001" if fix.quality in (2, 4, 5) else ","
    accuracy = f"{fix.accuracy:.3f}"
    return "".join(
        make_sentence(body)
        for body in (
            f"GNRMC,{when},A,{position},0.0,,{now:%d%m%y},,,{fix.mode}",
            f"GNGGA,{when},{position},{fix.quality},20,0.6,{altitude - GEOID_SEPARATION:.3f},M,"
            f"{GEOID_SEPARATION:.3f},M,{age}",
            f"GNGST,{when},{accuracy},{accuracy},{accuracy},0.0,{accuracy},{accuracy},"
            f"{fix.accuracy * 1.5:.3f}",
        )
    )


def serve(conn: socket.socket, args: argparse.Namespace) -> None:
    """Send epochs until the client leaves."""
    fix = FIXES[args.fix]
    while True:
        # The spread stays well within the accuracy the receiver reports
        north, east, up = (random.gauss(0, fix.accuracy / 2) for _ in range(3))
        epoch = make_epoch(
            args.lat + north / METERS_PER_DEGREE,
            args.lon + east / METERS_PER_DEGREE,
            args.alt + up,
            fix,
            datetime.now(UTC),
        )
        if args.heading is not None and fix.quality:
            epoch += make_heading(args.heading)
        try:
            conn.sendall(epoch.encode("ascii"))
        except OSError:
            return
        time.sleep(1 / args.rate)


def split_epochs(data: bytes) -> Iterator[tuple[float, bytes]]:
    """Split a recording into parts, each with the seconds that passed before it."""
    start, previous = 0, None
    delay = 0.0
    for match in EPOCH.finditer(data):
        if match["itow"]:
            kind, now, period = "ubx", int.from_bytes(match["itow"], "little") / 1000, WEEK
        else:
            now = int(match["h"]) * 3600 + int(match["m"]) * 60 + float(match["s"])
            kind, period = "nmea", DAY
        if previous is None:
            previous = (kind, now)
        # One kind sets the pace: the other counts leap seconds differently
        if kind != previous[0] or now == previous[1]:
            continue
        yield delay, data[start : match.start()]
        step = (now - previous[1]) % period
        delay = step if step <= MAX_STEP else 0.0
        start, previous = match.start(), (kind, now)
    if previous is None:
        for start in range(0, len(data), REPLAY_BYTES_PER_SECOND):
            yield float(start > 0), data[start : start + REPLAY_BYTES_PER_SECOND]
    else:
        yield delay, data[start:]


def replay(conn: socket.socket, data: bytes, speed: float) -> None:
    """Send a recording once, at the pace it was made."""
    for delay, part in split_epochs(data):
        time.sleep(delay / speed)
        try:
            conn.sendall(part)
        except OSError:
            return


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Mock NMEA GNSS receiver for QGroundControl")
    parser.add_argument("--host", default="127.0.0.1", help="Bind address (default: 127.0.0.1)")
    parser.add_argument("--port", type=int, default=2102, help="TCP port (default: 2102)")
    parser.add_argument("--fix", choices=FIXES, default="fixed", help="Fix (default: fixed)")
    parser.add_argument("--rate", type=float, default=2.0, help="Epochs per second (default: 2)")
    parser.add_argument("--lat", type=float, default=47.3977, help="Latitude in degrees")
    parser.add_argument("--lon", type=float, default=8.5456, help="Longitude in degrees")
    parser.add_argument("--alt", type=float, default=500.0, help="Height above the ellipsoid, m")
    parser.add_argument("--heading", type=float, help="Heading of a dual-antenna receiver, degrees")
    parser.add_argument("--replay", type=Path, metavar="FILE", help="Send a recording instead")
    parser.add_argument("--speed", type=float, default=1.0, help="Replay speed (default: 1)")
    return parser.parse_args(argv)


def main() -> None:
    logging.basicConfig(
        level=logging.INFO, format="%(asctime)s [%(levelname)s] %(message)s", datefmt="%H:%M:%S"
    )
    args = parse_args()
    recording = args.replay.read_bytes() if args.replay else None
    with socket.create_server((args.host, args.port)) as server:
        source = args.replay.name if args.replay else args.fix
        log.info("Mock GNSS receiver (%s) on TCP %s:%d", source, args.host, args.port)
        try:
            while True:
                conn, address = server.accept()
                log.info("Connection from %s:%d", *address[:2])
                with conn:
                    if recording is None:
                        serve(conn, args)
                    else:
                        replay(conn, recording, args.speed)
                log.info("Client disconnected")
        except KeyboardInterrupt:
            log.info("Shutting down")


if __name__ == "__main__":
    main()
