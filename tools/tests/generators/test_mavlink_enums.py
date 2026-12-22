"""Tests for MAVLink enum header generation (no Qt build required)."""

from __future__ import annotations

import textwrap

import pytest
from generators import mavlink_enums

STATE_ENUM = """\
typedef enum TEST_STATE
{
   TEST_STATE_UNKNOWN=-1,
   TEST_STATE_OK=1,
   TEST_STATE_ALIAS=TEST_STATE_OK,
   TEST_STATE_ENUM_END=2,
} TEST_STATE;
"""

FLAGS_ENUM = """\
typedef enum TEST_FLAGS
{
   TEST_FLAG_LOW=0x01,
   TEST_FLAG_HIGH=2147483648,
   TEST_FLAG_HIGH_HEX=0x80000000,
   TEST_FLAG_COMBINED=TEST_FLAG_LOW | TEST_FLAG_HIGH,
   TEST_FLAGS_ENUM_END=2147483649,
} TEST_FLAGS;
"""


@pytest.fixture
def dialect_dir(tmp_path):
    """Include guards and duplicate enums match generated dialect headers."""
    for name, enums in (
        (
            "zeta",
            (
                ("TEST_STATE", STATE_ENUM.replace("TEST_STATE_OK=1", "TEST_STATE_OK=99")),
                ("TEST_FLAGS", FLAGS_ENUM),
            ),
        ),
        ("alpha", (("TEST_STATE", STATE_ENUM),)),
    ):
        dialect = tmp_path / name
        dialect.mkdir()
        definitions = "".join(
            f"#ifndef HAVE_ENUM_{enum_name}\n#define HAVE_ENUM_{enum_name}\n{definition}#endif\n"
            for enum_name, definition in enums
        )
        (dialect / f"{name}.h").write_text(
            f"// ENUM DEFINITIONS\n{definitions}// MESSAGE DEFINITIONS\n"
        )
    return tmp_path


def test_qml_declares_enums_before_registering_them(dialect_dir):
    _, enum_bodies = mavlink_enums.build_enums_header(mavlink_enums.find_dialects(dialect_dir))
    qml_header = mavlink_enums.build_qml_header(enum_bodies)

    assert '#include "MAVLinkEnums.h"' in qml_header
    assert "namespace MAVLinkEnums {" in qml_header
    assert "Q_NAMESPACE" in qml_header
    assert "QML_NAMED_ELEMENT(MAVLinkEnums)" in qml_header
    # A `using ::NAME;` alias is invisible to moc: the namespace must hold real declarations.
    assert "using ::" not in qml_header
    assert "HAVE_ENUM_" not in qml_header
    for name, definition in zip(enum_bodies, (STATE_ENUM, FLAGS_ENUM), strict=True):
        declaration = definition.replace("typedef enum", "enum").replace(f"}} {name};", "};")
        expected = textwrap.indent(declaration + f"Q_ENUM_NS({name})", "    ")
        assert expected in qml_header
        assert qml_header.index("QML_NAMED_ELEMENT(MAVLinkEnums)") < qml_header.index(expected)


@pytest.mark.parametrize(
    ("last_value", "underlying_type"),
    [
        ("4294967295", ""),
        ("4294967296", " : quint64"),
        ("0x100000000", " : quint64"),
    ],
)
def test_qml_header_gives_enums_beyond_32_bits_a_64_bit_type(last_value, underlying_type):
    body = f"{{\n   WIDE_FLAG_LOW=1,\n   WIDE_FLAG_HIGH={last_value},\n}}"

    qml_header = mavlink_enums.build_qml_header({"WIDE_FLAGS": body, "NARROW": "{\n   A=1,\n}"})

    assert f"enum WIDE_FLAGS{underlying_type}\n" in qml_header
    assert "enum NARROW\n" in qml_header
    assert "#include <QtCore/QtTypes>" in qml_header


def test_first_dialect_wins_in_both_headers(dialect_dir, capsys):
    dialects = mavlink_enums.find_dialects(dialect_dir)
    enums_header, enum_bodies = mavlink_enums.build_enums_header(dialects)
    qml_header = mavlink_enums.build_qml_header(enum_bodies)

    assert [name for name, _ in dialects] == ["alpha", "zeta"]
    assert list(enum_bodies) == ["TEST_STATE", "TEST_FLAGS"]
    assert STATE_ENUM in enums_header
    assert FLAGS_ENUM in enums_header
    assert "#ifndef HAVE_ENUM_TEST_STATE" in enums_header
    assert 'extern "C" {' in enums_header
    for header in (enums_header, qml_header):
        assert header.count("enum TEST_STATE\n") == 1
        assert "TEST_STATE_OK=99" not in header
        assert header.index("enum TEST_STATE\n") < header.index("enum TEST_FLAGS\n")
    assert qml_header.count("Q_ENUM_NS(") == len(enum_bodies)
    assert "keeping first occurrence" in capsys.readouterr().err


def test_unterminated_enum_is_rejected(tmp_path):
    dialect = tmp_path / "broken"
    dialect.mkdir()
    (dialect / "broken.h").write_text(
        f"// ENUM DEFINITIONS\n{STATE_ENUM.replace('} TEST_STATE;', '}')}// MESSAGE DEFINITIONS\n"
    )

    with pytest.raises(SystemExit, match=r"'TEST_STATE'.*'broken'"):
        mavlink_enums.build_enums_header(mavlink_enums.find_dialects(tmp_path))


def test_enum_diagnostic_macros_are_dropped(tmp_path):
    annotated = (
        STATE_ENUM.replace("TEST_STATE_OK=1", "TEST_STATE_OK MAVLINK_ENUM_WIP=1")
        .replace(
            "TEST_STATE_UNKNOWN=-1",
            "TEST_STATE_UNKNOWN MAVLINK_ENUM_DEPRECATED MAVLINK_ENUM_SUPERSEDED=-1",
        )
        .replace("} TEST_STATE;", "} TEST_STATE MAVLINK_ENUM_DEPRECATED;")
    )
    dialect = tmp_path / "annotated"
    dialect.mkdir()
    (dialect / "annotated.h").write_text(
        f"// ENUM DEFINITIONS\n{annotated}// MESSAGE DEFINITIONS\n"
    )

    enums_header, enum_bodies = mavlink_enums.build_enums_header(
        mavlink_enums.find_dialects(tmp_path)
    )

    # MAVLinkEnums.h does not include mavlink's protocol.h, which defines the macros.
    assert STATE_ENUM in enums_header
    for header in (enums_header, mavlink_enums.build_qml_header(enum_bodies)):
        assert "MAVLINK_ENUM_" not in header


@pytest.mark.parametrize(
    "values,base",
    [
        ("LOW=-2147483648, HIGH=2147483647,", ""),
        ("LOW=0, HIGH=4294967295,", ""),
        ("LOW=-1, HIGH=2147483648,", " : qint64"),
        ("LOW=0, HIGH=4294967296,", " : quint64"),
        ("LOW=0, HIGH=0x8000000000,", " : quint64"),
        ("LOW=-2147483649, HIGH=1,", " : qint64"),
        ("LOW=-1, HIGH=4294967296,", " : qint64"),
        ("LOW=0, /* example HIGH=4294967296, */ HIGH=1,", ""),
        ("LOW=0, HIGH=4294967296", " : quint64"),
        ("LOW=-1, HIGH=4294967296", " : qint64"),
    ],
)
def test_qml_wide_enums_have_explicit_underlying_type(values, base):
    body = "{\n" + values + "\n}"
    header = mavlink_enums.build_qml_header({"TEST_WIDE": body})
    # Implicit enum bases work with GCC/Clang but truncate the wide values on MSVC.
    assert f"enum TEST_WIDE{base}\n" in header
    assert textwrap.indent(body, "    ") in header


@pytest.mark.parametrize("explicit_qml_paths", [False, True])
def test_main_generates_headers_without_rewriting_unchanged_files(
    dialect_dir, tmp_path, monkeypatch, capsys, explicit_qml_paths
):
    output_dir = tmp_path / "output"
    enums_path = output_dir / "MAVLinkEnums.h"
    qml_path = output_dir / ("explicit.h" if explicit_qml_paths else "MAVLinkEnumsQml.h")
    anchor_path = output_dir / ("explicit.cc" if explicit_qml_paths else "MAVLinkEnumsQml.cc")
    args = ["mavlink_enums.py", str(dialect_dir), str(enums_path)]
    if explicit_qml_paths:
        args.extend((str(qml_path), str(anchor_path)))
    monkeypatch.setattr(mavlink_enums.sys, "argv", args)

    mavlink_enums.main()

    assert "Generated 2 enums from 2 dialects" in capsys.readouterr().out
    _, enum_bodies = mavlink_enums.build_enums_header(mavlink_enums.find_dialects(dialect_dir))
    assert qml_path.read_text() == mavlink_enums.build_qml_header(enum_bodies)
    assert anchor_path.read_text() == mavlink_enums.build_qml_anchor_cc()
    output_paths = (enums_path, qml_path, anchor_path)
    original_mtimes = [path.stat().st_mtime_ns for path in output_paths]

    mavlink_enums.main()

    assert "up to date" in capsys.readouterr().out
    assert [path.stat().st_mtime_ns for path in output_paths] == original_mtimes
