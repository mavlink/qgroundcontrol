"""Tests for the vehicle config QML page generator's JSON schema validation."""

import json
import sys
from pathlib import Path

import pytest
from generators.config_qml.emit import generate_config_page_qml
from generators.config_qml.generate_pages import main as generate_config_pages
from generators.config_qml.model import ControlDef, PageDef, SectionDef, load_page_def

from .._helpers import REPO_ROOT


def _make_page_json(tmp_path: Path, page_data: dict) -> Path:
    p = tmp_path / "Test.VehicleConfig.json"
    p.write_text(json.dumps(page_data, indent=2), encoding="utf-8")
    return p


def _minimal_page(**extra) -> dict:
    data = {
        "fileType": "VehicleConfig",
        "version": 1,
        "sections": [
            {"title": "General", "controls": [{"param": "PARAM_ONE", "control": "textfield"}]},
        ],
    }
    data.update(extra)
    return data


def _section(data: dict) -> dict:
    return data["sections"][0]


def _control(data: dict) -> dict:
    return _section(data)["controls"][0]


_REPEAT = {"paramPrefix": "BATT", "probePostfix": "_MONITOR"}


@pytest.mark.parametrize(
    ("change", "error"),
    [
        pytest.param(lambda d: d.update(bogusRootKey=True), "bogusRootKey", id="unknown-root-key"),
        pytest.param(lambda d: _section(d).update(titel="typo"), "titel", id="unknown-section-key"),
        pytest.param(
            lambda d: _control(d).update(sliderMinn=5), "sliderMinn", id="unknown-control-key"
        ),
        pytest.param(
            lambda d: _section(d).update(repeat={"paramPrefix": "BATT", "startIdx": 1}),
            "startIdx",
            id="unknown-repeat-key",
        ),
        # A string where a control object belongs must not be treated as per-character keys
        pytest.param(
            lambda d: _section(d).update(controls=["PARAM_ONE"]),
            "must be a JSON object",
            id="non-object-control",
        ),
        pytest.param(
            lambda d: d.update(sections=42), "must be a JSON array", id="non-array-sections"
        ),
        pytest.param(
            lambda d: d.update(params=["PARAM_ONE"]),
            "must be a JSON object",
            id="non-object-params",
        ),
        # The error must identify WHICH param entry is wrong-shaped
        pytest.param(
            lambda d: d.update(params={"batteryCount": 42}), "batteryCount", id="bad-param-entry"
        ),
        # An object param without 'name' must not raise a bare KeyError
        pytest.param(
            lambda d: d.update(params={"batteryCount": {"required": True}}),
            "batteryCount",
            id="param-entry-without-name",
        ),
        # Must raise the validator's ValueError, not a TypeError from the {index} check
        pytest.param(
            lambda d: _section(d).update(title=42, repeat=_REPEAT),
            "section title",
            id="non-string-repeat-title",
        ),
        pytest.param(
            lambda d: _section(d).update(
                repeat={
                    **_REPEAT,
                    "enableParam": "MONITOR",
                    "disabledParamValue": "0",
                    "disabledSection": {"heading": 'Disabled "Batteries"'},
                }
            ),
            "disabledSection heading",
            id="unsafe-disabled-heading",
        ),
        pytest.param(
            lambda d: _control(d).update(label='A "label"'),
            "control label",
            id="unsafe-control-label",
        ),
        pytest.param(
            lambda d: _section(d).update(keywords=["esc\\motor"]),
            "section keyword",
            id="unsafe-keyword",
        ),
        # C++ VehicleComponent::sectionIds() cannot expand {index}, so repeat
        # titles using it would generate mismatched section IDs
        pytest.param(
            lambda d: _section(d).update(title="Battery {index}", repeat=_REPEAT),
            "index",
            id="index-placeholder-in-repeat-title",
        ),
        pytest.param(
            lambda d: d.update(params={"_p": 'BAD"PARAM'}), "param '_p' name", id="bad-params-entry"
        ),
        pytest.param(
            lambda d: d.update(params={"_p": {"name": "BAD PARAM", "required": True}}),
            "param '_p' name",
            id="bad-params-object-name",
        ),
        pytest.param(
            lambda d: _control(d).update(linkedParams={'BAD"PARAM': "value"}),
            "linkedParams key",
            id="bad-linked-param",
        ),
    ],
)
def test_invalid_page_rejected(tmp_path: Path, change, error: str):
    data = _minimal_page()
    change(data)
    with pytest.raises(ValueError, match=error):
        load_page_def(_make_page_json(tmp_path, data))


class TestUnknownKeyRejection:
    def test_comment_keys_accepted(self, tmp_path: Path):
        data = _minimal_page(comment="root note")
        data["sections"][0]["comment"] = "section note"
        data["sections"][0]["controls"][0]["comment"] = "control note"
        page = load_page_def(_make_page_json(tmp_path, data))
        assert len(page.sections[0].controls) == 1

    @pytest.mark.parametrize(
        ("key", "bad_value"),
        [
            ("dialogButton", "oops"),
            ("actionButton", 42),
            ("toggleCheckbox", [1]),
            ("options", ["not-an-object"]),
            ("linkedParams", ["not-an-object"]),
        ],
    )
    def test_non_object_nested_field_rejected(self, tmp_path: Path, key: str, bad_value):
        # Wrong-shaped nested values must fail with a schema error, not an AttributeError
        data = _minimal_page()
        data["sections"][0]["controls"][0][key] = bad_value
        with pytest.raises(ValueError, match=key):
            load_page_def(_make_page_json(tmp_path, data))


class TestQmlUnsafeStringRejection:
    """Strings embedded in generated QML literals must not contain quote/backslash/newline."""

    @pytest.mark.parametrize("bad_char", ['"', "\\", "\n"])
    def test_unsafe_section_title_rejected(self, tmp_path: Path, bad_char: str):
        data = _minimal_page()
        data["sections"][0]["title"] = f"Bad{bad_char}Title"
        with pytest.raises(ValueError, match="section title"):
            load_page_def(_make_page_json(tmp_path, data))

    def test_safe_strings_accepted(self, tmp_path: Path):
        data = _minimal_page()
        data["sections"][0]["title"] = "ESC's & Motors (12-inch)"
        page = load_page_def(_make_page_json(tmp_path, data))
        assert page.sections[0].title == "ESC's & Motors (12-inch)"


class TestParamNameValidation:
    @pytest.mark.parametrize("bad_name", ['BAD"PARAM', "BAT[1]", "A B", "x\\y"])
    def test_bad_control_param_rejected(self, tmp_path: Path, bad_name: str):
        data = _minimal_page()
        data["sections"][0]["controls"][0]["param"] = bad_name
        with pytest.raises(ValueError, match="control param"):
            load_page_def(_make_page_json(tmp_path, data))

    @pytest.mark.parametrize("key", ["paramPrefix", "probePostfix", "enableParam"])
    def test_bad_repeat_param_fragment_rejected(self, tmp_path: Path, key: str):
        data = _minimal_page()
        data["sections"][0]["repeat"] = {
            "paramPrefix": "BATT",
            "probePostfix": "_MONITOR",
            "enableParam": "_MONITOR",
            "disabledParamValue": "0",
            key: 'X"Y',
        }
        with pytest.raises(ValueError, match=f"repeat {key}"):
            load_page_def(_make_page_json(tmp_path, data))

    def test_noremap_prefix_accepted(self, tmp_path: Path):
        data = _minimal_page(params={"_alt": {"name": "noremap.RTL_ALT_M", "existsOnly": True}})
        page = load_page_def(_make_page_json(tmp_path, data))
        assert 'controller.parameterExists(-1, "noremap.RTL_ALT_M")' in generate_config_page_qml(
            page
        )


class TestQmlStringEscaping:
    """Free-text fields that bypass require_qml_safe_string must still emit valid literals."""

    def test_description_quotes_and_backslashes_escaped(self, tmp_path: Path):
        data = _minimal_page()
        data["sections"][0]["controls"][0].update(
            {"control": "factslider", "description": 'Say "hi" to C:\\temp'}
        )
        qml = generate_config_page_qml(load_page_def(_make_page_json(tmp_path, data)))
        assert (
            'headingDescription: qsTranslate("Test.VehicleConfig.json", "Say \\"hi\\" to C:\\\\temp")'
            in qml
        )

    def test_unvalidated_param_is_still_escaped(self):
        # Defense in depth for definitions built without load_page_def
        page = PageDef(
            json_filename="T.json",
            sections=[SectionDef(title="S", controls=[ControlDef(param='BAD"PARAM')])],
        )
        qml = generate_config_page_qml(page)
        assert 'controller.getParameterFact(-1, "BAD\\"PARAM", false)' in qml
        assert '"BAD"PARAM"' not in qml


class TestRealPageDefinitions:
    """Audit: every VehicleConfig.json in the repo must load under strict validation."""

    @pytest.mark.parametrize(
        "json_path",
        sorted((REPO_ROOT / "src").rglob("*.VehicleConfig.json")),
        ids=lambda p: p.name,
    )
    def test_real_page_loads(self, json_path: Path):
        page = load_page_def(json_path)
        assert page.sections


def test_cli_preserves_unchanged_output_timestamps(tmp_path: Path, monkeypatch) -> None:
    output_dir = tmp_path / "generated"
    pages_dir = tmp_path / "pages"
    pages_dir.mkdir()
    _make_page_json(pages_dir, _minimal_page())
    monkeypatch.setattr(
        sys,
        "argv",
        [
            "generate_pages",
            "--pages-dir",
            str(pages_dir),
            "--output-dir",
            str(output_dir),
        ],
    )

    generate_config_pages()
    timestamps = {path.name: path.stat().st_mtime_ns for path in output_dir.glob("*.qml")}
    generate_config_pages()

    assert timestamps
    assert timestamps == {path.name: path.stat().st_mtime_ns for path in output_dir.glob("*.qml")}


def test_cli_list_outputs_names_each_page_without_writing(
    tmp_path: Path, monkeypatch, capsys
) -> None:
    pages_dir = tmp_path / "pages"
    pages_dir.mkdir()
    for name in ("Safety", "Power"):
        (pages_dir / f"{name}.VehicleConfig.json").write_text(
            json.dumps(_minimal_page()), encoding="utf-8"
        )
    monkeypatch.chdir(tmp_path)
    monkeypatch.setattr(
        sys, "argv", ["generate_pages", "--list-outputs", "--pages-dir", str(pages_dir)]
    )

    generate_config_pages()

    assert capsys.readouterr().out.splitlines() == ["PowerComponent.qml", "SafetyComponent.qml"]
    assert sorted(path.name for path in tmp_path.iterdir()) == ["pages"]
