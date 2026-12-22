"""Tests for tools/simulation/generate_ardupilot_mock_params.py (needs pymavlink from the `simulation` group)."""

import pytest

pytest.importorskip("pymavlink")

from simulation import generate_ardupilot_mock_params as generator

VEHICLEINFO = """
class VehicleInfo(object):
    def __init__(self):
        self.options = {
    "ArduCopter": {
        "default_frame": "quad",
        "frames": {
            "quad": {"model": "+", "waf_target": "bin/arducopter", "default_params_filename": "default_params/copter.parm"},
        },
    },
    "ArduPlane": {
        "default_frame": "plane",
        "frames": {
            "plane": {"waf_target": "bin/arduplane", "default_params_filename": ["models/plane.parm", "extra.parm"]},
        },
    },
}
"""


@pytest.mark.parametrize(
    ("tag", "key"),
    [
        ("Copter-4.2.3", "ArduCopter"),
        ("ArduSub-4.1.2", "ArduSub"),
        ("Sub-4.7.3", "ArduSub"),
    ],
)
def test_release_tag_names_its_vehicle(tag, key):
    assert generator.vehicle_for_tag(tag).vehicleinfo_key == key


@pytest.mark.parametrize("tag", ["Tracker-4.6.0", "Copter", "ArduPilot-4.6.0-beta1"])
def test_non_vehicle_tag_is_rejected(tag):
    with pytest.raises(ValueError):
        generator.vehicle_for_tag(tag)


@pytest.mark.parametrize(
    ("prefix", "expected"),
    [
        ("Copter", generator.Frame("bin/arducopter", "+", ["default_params/copter.parm"])),
        ("Plane", generator.Frame("bin/arduplane", "plane", ["models/plane.parm", "extra.parm"])),
    ],
)
def test_default_frame_follows_vehicleinfo(prefix, expected):
    assert generator.default_frame(VEHICLEINFO, generator.VEHICLES[prefix]) == expected


@pytest.mark.parametrize("with_defaults", [False, True])
def test_param_pck_values_types_and_defaults(with_defaults):
    params = [(b"ACRO_OPTIONS", -1, 1), (b"WPNAV_SPEED", 1000.0, 4)]
    defaults = [(b"ACRO_OPTIONS", 0, 1), (b"WPNAV_SPEED", 500.0, 4)] if with_defaults else None
    assert generator.params_from_pck(params, defaults) == {
        "ACRO_OPTIONS": generator.Param(-1, 2, 0 if with_defaults else None),
        "WPNAV_SPEED": generator.Param(1000.0, 9, 500.0 if with_defaults else None),
    }


HEADER = [
    "# Onboard parameters for Vehicle 1",
    "#",
    "# Stack: ArduPilot",
    "# Vehicle: Multi-Rotor",
    "# Version: 4.2.3",
    "# Git Revision: a480c0a74a",
    "#",
]


def test_params_are_written_sorted_in_qgc_format():
    params = {
        "WPNAV_SPEED": generator.Param(1000.0, 9),
        "ACRO_OPTIONS": generator.Param(-1.0, 2),
        "ACRO_RP_EXPO": generator.Param(0.30000001192092896, 9),
    }
    text = generator.format_params(params, generator.VEHICLES["Copter"], "4.2.3", "a480c0a74a")
    assert text.splitlines() == [
        *HEADER,
        "# Vehicle-Id Component-Id Name Value Type",
        "1\t1\tACRO_OPTIONS\t-1\t2",
        "1\t1\tACRO_RP_EXPO\t0.300000011920928955\t9",
        "1\t1\tWPNAV_SPEED\t1000.000000000000000000\t9",
    ]


def test_defaults_are_written_as_sixth_column():
    params = {
        "WPNAV_SPEED": generator.Param(1000.0, 9, 500.0),
        "ACRO_OPTIONS": generator.Param(-1, 2, -1),
    }
    text = generator.format_params(params, generator.VEHICLES["Copter"], "4.2.3", "a480c0a74a")
    assert text.splitlines() == [
        *HEADER,
        "# Vehicle-Id Component-Id Name Value Type Default",
        "1\t1\tACRO_OPTIONS\t-1\t2\t-1",
        "1\t1\tWPNAV_SPEED\t1000.000000000000000000\t9\t500.000000000000000000",
    ]
