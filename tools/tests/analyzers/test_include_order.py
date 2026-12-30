"""Tests for include_order.py; the include-order hook checks the repository itself."""

from __future__ import annotations

from typing import TYPE_CHECKING

import pytest
from analyzers.include_order import CONFIG, main

if TYPE_CHECKING:
    from pathlib import Path

SETTINGS_IN_VEHICLE = "src/Settings/Settings.cc:1: includes Vehicle/Vehicle.h, but src/Vehicle is higher than src/Settings"


@pytest.mark.parametrize(
    ("include", "exceptions", "expected"),
    [
        ('#include "Settings.h"', "", None),
        ('#include "Utilities/Math.h"', "", None),
        ('#include "Protocol.h"', "", None),
        ("#include <QtCore/QObject>", "", None),
        ('// #include "Vehicle.h"', "", None),
        ('#include "Vehicle.h"', "", SETTINGS_IN_VEHICLE),
        ('  #  include "Vehicle/Vehicle.h"  // why', "", SETTINGS_IN_VEHICLE),
        ('#include "../Vehicle/Vehicle.h"', "", SETTINGS_IN_VEHICLE),
        ('#include "App.h"', "", "includes App.h, but src/ itself is higher than src/Settings"),
        ('#include "New.h"', "", f"{CONFIG}: add src/New to the folders"),
        ('#include "Vehicle.h"', '"Settings/Settings.cc" = ["Vehicle/Vehicle.h"]', None),
        # An excepted file still may not include more, and an exception goes when its include does.
        (
            '#include "Vehicle.h"',
            '"Settings/Settings.cc" = ["App.h"]',
            SETTINGS_IN_VEHICLE,
        ),
        (
            "",
            '"Settings/Settings.cc" = ["Vehicle/Vehicle.h"]',
            "remove the exception for Vehicle/Vehicle.h in Settings/Settings.cc",
        ),
        # The nearest of two headers with the same name
        ('#include "Types.h"', "", None),
    ],
)
def test_only_lower_folders_may_be_included(
    tmp_path: Path,
    capsys: pytest.CaptureFixture[str],
    include: str,
    exceptions: str,
    expected: str | None,
) -> None:
    for header in (
        "Utilities/Math.h",
        "Settings/Settings.h",
        "Settings/Types.h",
        "Vehicle/Types.h",
        "Vehicle/Core/Protocol.h",
        "Vehicle/Vehicle.h",
        "App.h",
    ):
        path = tmp_path / "src" / header
        path.parent.mkdir(parents=True, exist_ok=True)
        path.touch()
    if "New.h" in include:
        (tmp_path / "src/New").mkdir()
        (tmp_path / "src/New/New.h").touch()
    (tmp_path / "src/Settings/Settings.cc").write_text(f"{include}\n")
    config = tmp_path / CONFIG
    config.parent.mkdir(parents=True)
    config.write_text(
        f'folders = ["Utilities", "Vehicle/Core", "Settings", "Vehicle", "."]\n[exceptions]\n{exceptions}\n'
    )

    result = main([str(tmp_path)])

    output = capsys.readouterr().out
    assert result == (expected is not None)
    assert (expected or "") in output
    assert bool(output) == bool(result)


def test_nested_library_cannot_include_its_parent(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    library = tmp_path / "src/GPS/NTRIP/HTTP"
    library.mkdir(parents=True)
    (library / "Session.cc").write_text('#include "Manager.h"\n')
    (library.parent / "Manager.h").touch()
    config = tmp_path / CONFIG
    config.parent.mkdir(parents=True)
    config.write_text('folders = ["GPS/NTRIP/HTTP", "GPS", "."]\n')

    assert main([str(tmp_path)]) == 1
    assert "src/GPS is higher than src/GPS/NTRIP/HTTP" in capsys.readouterr().out
