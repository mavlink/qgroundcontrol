"""Tests for mavlink_instance_fields generator."""

import textwrap

import pytest
from generators.mavlink_instance_fields import (
    extract_instance_fields,
    generate_header,
    resolve_includes,
)


@pytest.fixture
def xml_dir(tmp_path):
    """Create a minimal MAVLink XML structure for testing."""
    # minimal.xml - no instance fields
    (tmp_path / "minimal.xml").write_text(
        textwrap.dedent("""\
        <?xml version="1.0"?>
        <mavlink>
          <messages>
            <message id="0" name="HEARTBEAT">
              <field type="uint8_t" name="type">Type</field>
            </message>
          </messages>
        </mavlink>
    """)
    )

    # common.xml - includes minimal, has instance fields
    (tmp_path / "common.xml").write_text(
        textwrap.dedent("""\
        <?xml version="1.0"?>
        <mavlink>
          <include>minimal.xml</include>
          <messages>
            <message id="147" name="BATTERY_STATUS">
              <field type="uint8_t" name="id" instance="true">Battery ID</field>
              <field type="uint8_t" name="battery_function">Function</field>
            </message>
            <message id="132" name="DISTANCE_SENSOR">
              <field type="uint8_t" name="sensor_id" instance="true">Sensor ID</field>
              <field type="uint8_t" name="type">Type</field>
            </message>
            <message id="251" name="NAMED_VALUE_FLOAT">
              <field type="char[10]" name="name" instance="true">Name</field>
              <field type="float" name="value">Value</field>
            </message>
            <message id="100" name="NO_INSTANCE">
              <field type="uint8_t" name="id">Regular field</field>
            </message>
          </messages>
        </mavlink>
    """)
    )

    # all.xml - includes common
    (tmp_path / "all.xml").write_text(
        textwrap.dedent("""\
        <?xml version="1.0"?>
        <mavlink>
          <include>common.xml</include>
        </mavlink>
    """)
    )

    return tmp_path


class TestResolveIncludes:
    """Test XML include resolution."""

    def test_no_circular(self, xml_dir):
        """Circular includes don't infinite loop."""
        (xml_dir / "a.xml").write_text(
            textwrap.dedent("""\
            <?xml version="1.0"?>
            <mavlink><include>b.xml</include></mavlink>
        """)
        )
        (xml_dir / "b.xml").write_text(
            textwrap.dedent("""\
            <?xml version="1.0"?>
            <mavlink><include>a.xml</include></mavlink>
        """)
        )
        paths = resolve_includes(xml_dir, "a")
        assert len(paths) == 2


class TestGenerateHeader:
    """Test header generation."""

    def test_generates_valid_header(self, xml_dir):
        paths = resolve_includes(xml_dir, "common")
        fields = extract_instance_fields(paths)
        header = generate_header(fields)
        assert "#pragma once" in header
        assert "QMap<quint32, QString>" in header
        assert '{147, QStringLiteral("id")}' in header
        assert '{132, QStringLiteral("sensor_id")}' in header
        assert "BATTERY_STATUS" in header
