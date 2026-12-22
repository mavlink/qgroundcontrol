"""Tests for tools/simulation/mock_gnss_receiver.py."""

from __future__ import annotations

import socket
import threading
from datetime import UTC, datetime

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
