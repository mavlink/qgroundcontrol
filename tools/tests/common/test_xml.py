"""Tests for safe XML parsing."""

from __future__ import annotations

from typing import TYPE_CHECKING

import pytest
from common.xml import XMLParseError, xml_parse

if TYPE_CHECKING:
    from pathlib import Path


def test_parser_rejects_entity_declarations(tmp_path: Path) -> None:
    path = tmp_path / "entity.xml"
    path.write_text('<!DOCTYPE foo [<!ENTITY xxe "bad">]><foo/>', encoding="utf-8")
    with pytest.raises(XMLParseError):
        xml_parse(path)
