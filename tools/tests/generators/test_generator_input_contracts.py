"""Reject malformed nested definitions before producing invalid source files."""

from __future__ import annotations

import json

import pytest
from generators._jinja import make_env
from generators.common.controls import parse_button, qml_string, qml_tr

_TRICKY = 'Say "hi" to C:\\temp\n°'


def test_non_string_button_text_rejected():
    with pytest.raises(ValueError, match="text"):
        parse_button({"text": 3})


def test_qml_string_escapes_quotes_backslashes_and_newlines():
    literal = qml_string(_TRICKY)
    assert literal == '"Say \\"hi\\" to C:\\\\temp\\n°"'
    assert json.loads(literal) == _TRICKY


def test_qml_string_leaves_plain_text_unescaped():
    assert qml_string("Battery 1") == '"Battery 1"'


def test_qml_tr_escapes_text_and_context():
    assert qml_tr('a "b"') == 'qsTr("a \\"b\\"")'
    assert qml_tr("x\\y", 'C"tx') == 'qsTranslate("C\\"tx", "x\\\\y")'


def test_make_env_registers_qml_string_filter(tmp_path):
    (tmp_path / "t.qml.j2").write_text("text: {{ value|qml_string }}", encoding="utf-8")
    rendered = make_env(tmp_path).get_template("t.qml.j2").render(value=_TRICKY)
    assert rendered == f"text: {qml_string(_TRICKY)}"
