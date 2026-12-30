"""Tests for the list of files MAVLink's generator reads."""

from pathlib import Path

import pytest
from generators.mavlink_inputs import depfile, generator_inputs


@pytest.fixture
def mavlink_dir(tmp_path):
    for name, contents in {
        "message_definitions/v1.0/all.xml": "<mavlink><include>common.xml</include></mavlink>",
        "message_definitions/v1.0/common.xml": "<mavlink><include>minimal.xml</include></mavlink>",
        "message_definitions/v1.0/minimal.xml": "<mavlink/>",
        "message_definitions/v1.0/unrelated.xml": "<mavlink/>",
        "pymavlink/tools/mavgen.py": "",
        "pymavlink/generator/mavgen_c.py": "",
        "pymavlink/generator/mavschema.xsd": "",
        "pymavlink/generator/C/include_v2.0/protocol.h": "",
        "pymavlink/generator/CPP11/include_v2.0/message.hpp": "",
    }.items():
        path = tmp_path / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(contents)
    return tmp_path


def test_lists_included_xml_and_the_c_generator(mavlink_dir):
    inputs = {
        path.relative_to(mavlink_dir).as_posix() for path in generator_inputs(mavlink_dir, "all")
    }
    assert inputs == {
        "message_definitions/v1.0/all.xml",
        "message_definitions/v1.0/common.xml",
        "message_definitions/v1.0/minimal.xml",
        "pymavlink/tools/mavgen.py",
        "pymavlink/generator/mavgen_c.py",
        "pymavlink/generator/mavschema.xsd",
        "pymavlink/generator/C/include_v2.0/protocol.h",
    }


def test_rejects_an_unknown_dialect(mavlink_dir):
    with pytest.raises(FileNotFoundError, match=r"nope\.xml"):
        generator_inputs(mavlink_dir, "nope")


def test_depfile_escapes_what_make_treats_specially():
    assert (
        depfile(Path("/b/x.stamp"), [Path("/a b/c#d$e.xml"), Path("/f.xml")])
        == "/b/x.stamp: \\\n  /a\\ b/c\\#d$$e.xml \\\n  /f.xml\n"
    )
