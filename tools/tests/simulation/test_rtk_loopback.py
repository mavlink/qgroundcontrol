"""Tests for tools/simulation/rtk_loopback.py."""

from __future__ import annotations

import math
import socket
import struct
import sys

import pytest
from simulation import mock_ntrip_caster as caster
from simulation import rtk_loopback as loopback

# RTCM 1005 frame from a real receiver, shared with QuectelProtocolTest.cc.
RECEIVER_1005_FRAME = bytes.fromhex("d300133ed122033a2266a8ee8b4a8c4d3507a1bddfbfbb0a12")
POSITION = (4278000.25, 643000.5, 4672000.75)
STATION_ID = 7
# The station ID follows the 4 bits that complete the message ID
GPS_FRAME = caster.make_rtcm_frame(1077, bytes((STATION_ID >> 4, STATION_ID, *range(30))))
NMEA = b"$GNGGA,,,,,,0,,,,,,,,*78\r\n"
UBX = loopback.make_ubx(loopback.UBX_NAV_PVT, b"\xd3\x00\x01")
TIMEOUT_SECONDS = 5


def _take(data: bytes) -> tuple[list[tuple[str, bytes]], bytes]:
    buffer = bytearray(data)
    return loopback.take_messages(buffer), bytes(buffer)


def _recv_exact(sock: socket.socket, size: int) -> bytes:
    data = b""
    while len(data) < size:
        chunk = sock.recv(size - len(data))
        assert chunk, f"connection closed after {len(data)} of {size} bytes"
        data += chunk
    return data


def test_make_ubx_matches_documented_poll() -> None:
    assert loopback.make_ubx((0x0A, 0x04)) == bytes.fromhex("b5620a0400000e34")


def test_messages_are_separated() -> None:
    messages, rest = _take(NMEA + GPS_FRAME + UBX + NMEA)

    assert messages == [("other", NMEA), ("rtcm", GPS_FRAME), ("ubx", UBX), ("other", NMEA)]
    assert rest == b""


@pytest.mark.parametrize("message", [GPS_FRAME, UBX], ids=["rtcm", "ubx"])
def test_partial_messages_wait_for_the_rest(message: bytes) -> None:
    for size in range(1, len(message)):
        assert _take(message[:size]) == ([], message[:size])


@pytest.mark.parametrize("message", [GPS_FRAME, UBX], ids=["rtcm", "ubx"])
def test_damaged_messages_do_not_hide_the_next(message: bytes) -> None:
    damaged = message[:-1] + bytes((message[-1] ^ 0xFF,))
    messages, _ = _take(damaged + GPS_FRAME)

    assert messages[-1] == ("rtcm", GPS_FRAME)
    assert b"".join(data for _, data in messages) == damaged + GPS_FRAME


def test_base_position_reads_1005_frames() -> None:
    frame = caster.make_rtcm_1005((-POSITION[0], *POSITION[1:]), STATION_ID)
    assert loopback.base_position(frame) == (-POSITION[0], *POSITION[1:])
    assert loopback.rtcm_station_id(frame) == STATION_ID
    # A real base is on the surface of the earth
    assert 6.35e6 < math.hypot(*loopback.base_position(RECEIVER_1005_FRAME)) < 6.39e6


@pytest.mark.skipif(sys.platform == "win32", reason="the script needs POSIX serial ports")
class TestLoopback:
    @pytest.fixture
    def rig(self):
        """A loopback with a socket as its receiver, connected receiver and NTRIP clients."""
        receiver, device = socket.socketpair()
        bridge, ntrip = (socket.create_server(("127.0.0.1", 0)) for _ in range(2))
        rig = loopback.Loopback(device.fileno(), bridge, ntrip)
        client = socket.create_connection(bridge.getsockname(), TIMEOUT_SECONDS)
        corrections = socket.create_connection(ntrip.getsockname(), TIMEOUT_SECONDS)
        receiver.settimeout(TIMEOUT_SECONDS)
        corrections.sendall(f"GET /{loopback.MOUNTPOINT} HTTP/1.1\r\n\r\n".encode())
        while not (rig.client and rig.streams):
            rig.step(0.01)
        assert _recv_exact(corrections, 14) == b"ICY 200 OK\r\n\r\n"
        yield rig, receiver, client, corrections
        for connection in (receiver, device, bridge, ntrip, client, corrections, rig.client):
            if connection:
                connection.close()

    @staticmethod
    def _report_position(receiver: socket.socket) -> None:
        centimeters = (round(value * 100) for value in POSITION)
        payload = struct.pack("<IiiiI", 0, *centimeters, 100)
        receiver.sendall(loopback.make_ubx(loopback.UBX_NAV_POSECEF, payload))

    def test_measurements_return_as_corrections(self, rig) -> None:
        loop, receiver, client, corrections = rig
        # Without a base position the measurements are no use as corrections
        receiver.sendall(GPS_FRAME)
        loop.step()
        self._report_position(receiver)
        receiver.sendall(GPS_FRAME + NMEA)
        while not loop.position:
            loop.step()

        expected = caster.make_rtcm_1005(POSITION, STATION_ID) + GPS_FRAME
        assert _recv_exact(corrections, len(expected)) == expected
        assert _recv_exact(client, len(NMEA)) == NMEA

    def test_configuring_the_receiver_ends_the_loop(self, rig) -> None:
        loop, receiver, client, corrections = rig
        self._report_position(receiver)
        loop.step()
        client.sendall(GPS_FRAME)
        loop.step()
        assert loop.looping

        client.sendall(UBX)
        while loop.looping:
            loop.step()
        receiver.sendall(GPS_FRAME)
        loop.step()

        assert _recv_exact(client, len(GPS_FRAME)) == GPS_FRAME
        corrections.setblocking(False)
        with pytest.raises(BlockingIOError):
            corrections.recv(1)

    def test_refused_settings_are_an_error(self, rig) -> None:
        loop, receiver, _, _ = rig
        loop.configure()
        assert loopback.make_configuration() in receiver.recv(4096)
        receiver.sendall(loopback.make_ubx(loopback.UBX_ACK_NAK, bytes(loopback.UBX_CFG_VALSET)))
        with pytest.raises(OSError, match="refused"):
            loop.step()
