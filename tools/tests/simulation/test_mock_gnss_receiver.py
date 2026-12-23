"""Tests for tools/simulation/mock_gnss_receiver.py."""

from __future__ import annotations

import socket
import threading
from datetime import UTC, datetime
from unittest.mock import Mock

import pytest
from simulation import mock_gnss_receiver as mock

NOW = datetime(2026, 1, 2, 3, 4, 5, 670000, UTC)


def _fields(epoch: str) -> dict[str, list[str]]:
    sentences = {}
    for line in epoch.splitlines():
        body, _, checksum = line.removeprefix("$").partition("*")
        assert mock.make_sentence(body) == f"${body}*{checksum}\r\n"
        fields = body.split(",")
        sentences[fields[0]] = fields
    return sentences


def test_checksum_matches_known_sentence() -> None:
    assert mock.make_sentence("GNGGA,,,,,,0,,,,,,,,") == "$GNGGA,,,,,,0,,,,,,,,*78\r\n"


@pytest.mark.parametrize("name", mock.FIXES)
def test_epoch_reports_the_fix(name: str) -> None:
    fix = mock.FIXES[name]
    sentences = _fields(mock.make_epoch(-33.5, 151.25, 100.0, fix, NOW))

    rmc, gga = sentences["GNRMC"], sentences["GNGGA"]
    assert (len(rmc), len(gga)) == (13, 15)
    assert (rmc[1], rmc[9], rmc[12]) == ("030405.67", "020126", fix.mode)
    assert gga[6] == str(fix.quality)
    if name == "none":
        assert rmc[2] == "V"
        assert "GNGST" not in sentences
        return
    assert rmc[2] == "A"
    assert gga[2:6] == ["3330.0000000", "S", "15115.0000000", "E"]
    assert float(gga[9]) + float(gga[11]) == 100.0
    assert float(sentences["GNGST"][6]) == fix.accuracy


def test_minutes_never_round_up_to_sixty() -> None:
    gga = _fields(mock.make_epoch(9.99999999999, 0, 0, mock.FIXES["3d"], NOW))["GNGGA"]
    assert gga[2] == "1000.0000000"


def test_heading_is_true_and_in_degrees() -> None:
    assert _fields(mock.make_heading(90))["GNHDT"] == ["GNHDT", "90.00", "T"]


@pytest.mark.parametrize(
    ("options", "sent"),
    [([], False), (["--heading", "0"], True), (["--heading", "0", "--fix", "none"], False)],
)
def test_serves_the_heading_with_a_fix(options: list[str], sent: bool) -> None:
    client = Mock()
    client.sendall.side_effect = [None, OSError]
    mock.serve(client, mock.parse_args(["--rate", "1000", *options]))
    epoch = client.sendall.call_args_list[0].args[0]
    assert (b"$GNHDT,0.00,T" in epoch) == sent


def test_serves_until_the_client_leaves() -> None:
    client, server = socket.socketpair()
    thread = threading.Thread(
        target=mock.serve, args=(server, mock.parse_args(["--rate", "100"])), daemon=True
    )
    thread.start()
    client.settimeout(5)
    assert client.recv(6) == b"$GNRMC"
    client.close()
    thread.join(5)
    server.close()
    assert not thread.is_alive()


def _pvt(itow_ms: int) -> bytes:
    return b"\xb5\x62\x01\x07\x5c\x00" + itow_ms.to_bytes(4, "little") + bytes(90)


def _rmc(time: str) -> bytes:
    return mock.make_sentence(f"GNRMC,{time},V,,,,,,,010126,,,N").encode()


def _gga(time: str) -> bytes:
    return mock.make_sentence(f"GNGGA,{time},,,,,0,00,99.99,,,,,,").encode()


@pytest.mark.parametrize(
    ("parts", "delays"),
    [
        pytest.param(
            [b"\x00" + _pvt(1000), _pvt(1200), _pvt(1400) + b"x"], [0, 0.2, 0.2], id="ubx"
        ),
        pytest.param([_pvt(604799500), _pvt(500)], [0, 1.0], id="ubx-new-week"),
        pytest.param(
            [_rmc("235959.50") + _gga("235959.50"), _rmc("000000.00")], [0, 0.5], id="nmea"
        ),
        pytest.param([_pvt(1000) + _rmc("000101.00"), _pvt(2000)], [0, 1.0], id="mixed"),
        pytest.param([_pvt(1000), _pvt(900000)], [0, 0], id="gap"),
        pytest.param([bytes(mock.REPLAY_BYTES_PER_SECOND), b"rest"], [0, 1.0], id="unknown"),
        pytest.param([_pvt(1000)], [0], id="one-epoch"),
    ],
)
def test_replay_keeps_the_pace(parts: list[bytes], delays: list[float]) -> None:
    epochs = list(mock.split_epochs(b"".join(parts)))
    assert [part for _, part in epochs] == parts
    assert [delay for delay, _ in epochs] == pytest.approx(delays)


def test_replay_sends_the_recording_unchanged() -> None:
    client, server = socket.socketpair()
    data = _pvt(1000) + _pvt(2000)
    with client, server:
        mock.replay(server, data, speed=1000)
        server.close()
        client.settimeout(5)
        assert client.recv(4096) == data
