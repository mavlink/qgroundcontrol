#!/usr/bin/env python3
"""
Get an RTK fix from a u-blox receiver on its own, to test QGroundControl's RTK features.

Shares the receiver as a serial-to-TCP bridge and runs an NTRIP caster that sends the receiver's own
measurements back to it as corrections, so it needs no base station, account, or internet connection.
The fix is precise but not accurate: the base position is wherever the receiver was at the start.

The loop stops once QGroundControl configures the receiver, such as when it starts a base, and
the receiver's own corrections pass through. Restart this script to loop again.

Usage:
    ./rtk_loopback.py /dev/ttyACM0

The receiver needs USB and carrier phase output (F9 or later). Only its RAM is changed: unplug it to
restore its settings. Linux and macOS only.
"""

from __future__ import annotations

import argparse
import logging
import math
import os
import queue
import select
import socket
import struct
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import _bootstrap as _bootstrap
from simulation import mock_ntrip_caster as caster

log = logging.getLogger("rtk-loopback")

MOUNTPOINT = "LOOPBACK"
RTCM_BASE_POSITION = 1005
UBX_ACK_NAK = (0x05, 0x00)
UBX_CFG_VALSET = (0x06, 0x8A)
UBX_NAV_POSECEF = (0x01, 0x01)
UBX_NAV_PVT = (0x01, 0x07)
MAX_UBX_PAYLOAD = 8192
CARRIER_SOLUTIONS = ("none", "RTK float", "RTK fixed")

# Configuration keys from the u-blox F9 interface descriptions
RECEIVER_SETTINGS = {
    0x20030001: 0,  # CFG-TMODE-MODE: not a base
    0x10770004: 1,  # CFG-USBINPROT-RTCM3X
    0x10780002: 1,  # CFG-USBOUTPROT-NMEA
    0x10780004: 1,  # CFG-USBOUTPROT-RTCM3X
    0x10930006: 1,  # CFG-NMEA-HIGHPREC
    0x209100D6: 1,  # CFG-MSGOUT-NMEA_ID_GST_USB, for the accuracy that averaging a base site needs
    0x209102CF: 1,  # CFG-MSGOUT-RTCM_3X_TYPE1077_USB
    0x209102D4: 1,  # CFG-MSGOUT-RTCM_3X_TYPE1087_USB
    0x2091031B: 1,  # CFG-MSGOUT-RTCM_3X_TYPE1097_USB
    0x209102D9: 1,  # CFG-MSGOUT-RTCM_3X_TYPE1127_USB
    0x20910306: 1,  # CFG-MSGOUT-RTCM_3X_TYPE1230_USB
}


def make_ubx(message: tuple[int, int], payload: bytes = b"") -> bytes:
    body = bytes(message) + struct.pack("<H", len(payload)) + payload
    a = b = 0
    for byte in body:
        a = (a + byte) & 0xFF
        b = (b + a) & 0xFF
    return b"\xb5\x62" + body + bytes((a, b))


def make_configuration() -> bytes:
    ram_only = bytes((0, 1, 0, 0))
    values = b"".join(struct.pack("<IB", *setting) for setting in RECEIVER_SETTINGS.items())
    return make_ubx(UBX_CFG_VALSET, ram_only + values)


def take_messages(buffer: bytearray) -> list[tuple[str, bytes]]:
    """Take the complete "rtcm" and "ubx" messages and the "other" bytes from the buffer."""
    messages: list[tuple[str, bytes]] = []
    other = bytearray()

    def take(kind: str, size: int) -> None:
        if other:
            messages.append(("other", bytes(other)))
            other.clear()
        messages.append((kind, bytes(buffer[:size])))
        del buffer[:size]

    while buffer:
        if buffer[0] == 0xD3:
            if len(buffer) < 3:
                break
            size = ((buffer[1] & 0x03) << 8 | buffer[2]) + 6
            if not buffer[1] & 0xFC:
                if len(buffer) < size:
                    break
                if caster.crc24q(bytes(buffer[:size])) == 0:
                    take("rtcm", size)
                    continue
        elif buffer[0] == 0xB5:
            if len(buffer) < 6 and buffer[1:2] in (b"", b"\x62"):
                break
            size = struct.unpack_from("<H", buffer, 4)[0] + 8 if len(buffer) >= 6 else 0
            if buffer[1] == 0x62 and 8 <= size <= MAX_UBX_PAYLOAD + 8:
                if len(buffer) < size:
                    break
                message = bytes(buffer[:size])
                if make_ubx((message[2], message[3]), message[6:-2]) == message:
                    take("ubx", size)
                    continue
        other.append(buffer.pop(0))
    if other:
        messages.append(("other", bytes(other)))
    return messages


def rtcm_message_id(frame: bytes) -> int:
    return frame[3] << 4 | frame[4] >> 4


def rtcm_station_id(frame: bytes) -> int:
    return (frame[4] & 0x0F) << 8 | frame[5]


def base_position(frame: bytes) -> tuple[float, float, float]:
    """The ECEF position in meters of an RTCM 1005 frame."""
    bits = int.from_bytes(frame[3:22], "big")
    raw = [bits >> shift & (1 << 38) - 1 for shift in (80, 40, 0)]
    x, y, z = ((value - (1 << 38) if value >> 37 else value) / 10000 for value in raw)
    return x, y, z


class LoopbackHandler(caster.ClientHandler):
    """Streams the frames put in its queue."""

    source_table = (
        f"STR;{MOUNTPOINT};{MOUNTPOINT};RTCM 3.3;1005(1),1077(1),1087(1),1097(1),1127(1),1230(1);2;"
        "GPS+GLO+GAL+BDS;LOOPBACK;;0.00;0.00;0;0;u-blox;none;N;N;0;\r\nENDSOURCETABLE\r\n"
    )
    mountpoints = frozenset({MOUNTPOINT})

    def __init__(self, conn, addr, args, streams: list[queue.SimpleQueue]):
        super().__init__(conn, addr, args)
        self.streams = streams

    def _stream_rtcm(self, mountpoint):
        frames: queue.SimpleQueue = queue.SimpleQueue()
        self.streams.append(frames)
        try:
            while self.running and self._read_nmea():
                try:
                    self._send(frames.get(timeout=0.2))
                except queue.Empty:
                    continue
        finally:
            self.streams.remove(frames)


class Loopback:
    """Passes data between the receiver and its TCP client, and sends its corrections to the caster's clients."""

    def __init__(self, receiver: int, bridge: socket.socket, ntrip: socket.socket):
        self.receiver = receiver
        self.bridge = bridge
        self.ntrip = ntrip
        self.client: socket.socket | None = None
        self.streams: list[queue.SimpleQueue] = []
        self.position: tuple[float, float, float] | None = None
        self.looping = True
        self._caster_args = caster.parse_args([])
        self._from_receiver = bytearray()
        self._from_client = bytearray()
        self._fix: tuple[int, str] | None = None
        self._base_reported = False
        self._next_poll = 0.0

    def configure(self) -> None:
        self._write(make_configuration())

    def step(self, timeout: float = 0.2) -> None:
        """Handle the data that is ready, waiting up to the timeout in seconds for some."""
        sources = [self.receiver, self.bridge, self.ntrip] + ([self.client] if self.client else [])
        for source in select.select(sources, [], [], timeout)[0]:
            if source is self.receiver:
                self._read_receiver()
            elif source is self.bridge:
                self._disconnect()
                self.client, address = self.bridge.accept()
                log.info("Receiver client connected from %s:%d", *address[:2])
            elif source is self.ntrip:
                conn, address = self.ntrip.accept()
                LoopbackHandler(conn, address, self._caster_args, self.streams).start()
            elif self.client and source is self.client:
                self._read_client(self.client)
        if self.looping and time.monotonic() >= self._next_poll:
            self._next_poll = time.monotonic() + 1
            self._write(make_ubx(UBX_NAV_PVT) + make_ubx(UBX_NAV_POSECEF))

    def _write(self, data: bytes) -> None:
        while data:
            select.select([], [self.receiver], [])
            data = data[os.write(self.receiver, data) :]

    def _disconnect(self) -> None:
        if self.client:
            self.client.close()
            self.client = None
            log.info("Receiver client disconnected")

    def _read_client(self, client: socket.socket) -> None:
        try:
            data = client.recv(65536)
        except OSError:
            data = b""
        if not data:
            self._disconnect()
            return
        if self.looping:
            self._from_client += data
            if any(kind == "ubx" for kind, _ in take_messages(self._from_client)):
                self.looping = False
                log.info("The client is configuring the receiver; stopped sending corrections back")
        self._write(data)

    def _read_receiver(self) -> None:
        data = os.read(self.receiver, 65536)
        if not data:
            raise OSError("the receiver was disconnected")
        self._from_receiver += data
        passed = b""
        for kind, message in take_messages(self._from_receiver):
            if not self.looping:
                passed += message
                if kind == "rtcm":
                    self._report_base(message)
            elif kind == "rtcm":
                self._send_back(message)
            elif kind == "ubx":
                self._handle_ubx((message[2], message[3]), message[6:-2])
            else:
                passed += message
        if passed and self.client:
            try:
                self.client.sendall(passed)
            except OSError:
                self._disconnect()

    def _send_back(self, frame: bytes) -> None:
        # Corrections are only usable with the position of their base
        if not self.position:
            return
        base = caster.make_rtcm_1005(self.position, rtcm_station_id(frame))
        # The receiver sends one GPS message per epoch
        frames = [base, frame] if rtcm_message_id(frame) == 1077 else [frame]
        for stream in list(self.streams):
            for item in frames:
                stream.put(item)

    def _handle_ubx(self, message: tuple[int, int], payload: bytes) -> None:
        if message == UBX_ACK_NAK and tuple(payload[:2]) == UBX_CFG_VALSET:
            raise OSError("the receiver refused the settings; it needs carrier phase output")
        if message == UBX_NAV_POSECEF and not self.position:
            x, y, z = (centimeters / 100 for centimeters in struct.unpack_from("<iii", payload, 4))
            # The receiver reports the center of the earth before its first fix
            if math.hypot(x, y, z) > 6e6:
                self.position = (x, y, z)
        if message == UBX_NAV_PVT:
            fix = (payload[20], CARRIER_SOLUTIONS[min(payload[21] >> 6, 2)])
            if fix != self._fix:
                self._fix = fix
                log.info("Receiver fix type %d, carrier solution: %s", *fix)

    def _report_base(self, frame: bytes) -> None:
        if self._base_reported or not self.position or rtcm_message_id(frame) != RTCM_BASE_POSITION:
            return
        self._base_reported = True
        distance = math.dist(base_position(frame), self.position)
        log.info("The receiver is a base, %.3f m from the position the caster sent", distance)


def open_receiver(device: str) -> int:
    import tty  # Not available on Windows

    receiver = os.open(device, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    tty.setraw(receiver)
    return receiver


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Give a u-blox receiver an RTK fix from its own measurements"
    )
    parser.add_argument("device", help="USB serial port of the receiver, such as /dev/ttyACM0")
    parser.add_argument("--host", default="127.0.0.1", help="Bind address (default: 127.0.0.1)")
    parser.add_argument("--port", type=int, default=2101, help="NTRIP port (default: 2101)")
    parser.add_argument(
        "--receiver-port", type=int, default=2102, help="TCP port of the receiver (default: 2102)"
    )
    return parser.parse_args(argv)


def main() -> int:
    logging.basicConfig(
        level=logging.INFO, format="%(asctime)s [%(levelname)s] %(message)s", datefmt="%H:%M:%S"
    )
    args = parse_args()
    # The caster logs the GGA of its clients, which holds the receiver's real position
    caster.log.setLevel(logging.WARNING)
    try:
        receiver = open_receiver(args.device)
        with (
            socket.create_server((args.host, args.receiver_port)) as bridge,
            socket.create_server((args.host, args.port)) as ntrip,
        ):
            log.info("Receiver: TCP %s:%d", args.host, args.receiver_port)
            log.info("NTRIP: %s:%d, mountpoint %s", args.host, args.port, MOUNTPOINT)
            loopback = Loopback(receiver, bridge, ntrip)
            loopback.configure()
            while True:
                loopback.step()
    except KeyboardInterrupt:
        return 0
    except OSError as e:
        log.error("%s", e)
        return 1


if __name__ == "__main__":
    sys.exit(main())
