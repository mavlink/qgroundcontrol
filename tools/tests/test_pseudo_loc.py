"""Tests for tools/translations/pseudo_loc.py."""

from __future__ import annotations

import xml.etree.ElementTree as ET
from typing import TYPE_CHECKING

import pytest

from translations import pseudo_loc

if TYPE_CHECKING:
    from pathlib import Path


@pytest.mark.parametrize(
    ("source", "expected"),
    [
        ("%1 of %L2", "[%1 ǒƒ %L2_]"),
        ("%n frame(s)", "[%n ƒŕȧm̃ė(ŝ)__]"),
        ("%Ln sensor(s)", "[%Ln ŝėńŝǒŕ(ŝ)___]"),
        ("%1% (%n packet(s))", "[%1% (%n ṗȧċķėṫ(ŝ))___]"),
    ],
)
def test_pseudo_loc_preserves_qt_placeholders(source: str, expected: str) -> None:
    assert pseudo_loc.pseudo_loc(source) == expected


def test_process_ts_writes_numerus_translations_as_plural_forms(tmp_path: Path) -> None:
    src = tmp_path / "qgc.ts"
    src.write_text(
        '<?xml version="1.0" encoding="utf-8"?>\n'
        "<!DOCTYPE TS>\n"
        '<TS version="2.1">\n'
        "<context>\n"
        "    <name>Demo</name>\n"
        "    <message>\n"
        "        <source>Save</source>\n"
        '        <translation type="unfinished"></translation>\n'
        "    </message>\n"
        '    <message numerus="yes">\n'
        "        <source>%n frame(s)</source>\n"
        '        <translation type="unfinished"><numerusform></numerusform></translation>\n'
        "    </message>\n"
        "</context>\n"
        "</TS>\n",
        encoding="utf-8",
    )
    dst = tmp_path / "qgc_source_eo.ts"

    assert pseudo_loc.process_ts(src, dst, language="eo") == 2

    plain, numerus = ET.parse(dst).getroot().iter("translation")
    assert plain.attrib == {}
    assert plain.text == "[Ŝȧv̇ė_]"
    assert len(plain) == 0

    assert numerus.attrib == {}
    assert not (numerus.text or "").strip()
    assert [form.tag for form in numerus] == ["numerusform"] * 2
    assert {form.text for form in numerus} == {"[%n ƒŕȧm̃ė(ŝ)__]"}
    assert not any((form.tail or "").strip() for form in numerus)


def test_process_ts_rejects_language_without_plural_form_count(tmp_path: Path) -> None:
    src = tmp_path / "qgc.ts"
    src.write_text('<TS version="2.1"></TS>\n', encoding="utf-8")
    dst = tmp_path / "qgc_source_ru.ts"

    with pytest.raises(ValueError, match="'ru'"):
        pseudo_loc.process_ts(src, dst, language="ru")

    assert not dst.exists()
