"""Tests for the settings QML page generator."""

import functools
import json
import re
import sys
from pathlib import Path

import pytest
from generators.common.controls import ButtonDef
from generators.common.validation import reject_unknown_keys, require_qml_safe_string
from generators.settings_qml import generate_pages as settings_generator
from generators.settings_qml.emit import generate_page_qml, generate_pages_model_qml
from generators.settings_qml.metadata import get_fact_type, load_settings_metadata
from generators.settings_qml.model import ControlDef, GroupDef, PageDef, load_page_def

from ._helpers import REPO_ROOT


def _make_settings_dir(tmp_path: Path, facts: dict[str, list[dict]]) -> Path:
    """Create a Settings dir with one SettingsGroup.json per stem in `facts`."""
    settings_dir = tmp_path / "Settings"
    settings_dir.mkdir()
    for stem, fact_list in facts.items():
        data = {
            "version": 1,
            "fileType": "FactMetaData",
            "QGC.MetaData.Facts": fact_list,
        }
        (settings_dir / f"{stem}.SettingsGroup.json").write_text(json.dumps(data), encoding="utf-8")
    return settings_dir


def _make_page_json(tmp_path: Path, page_data: dict) -> Path:
    """Write a page UI definition JSON to a temp file."""
    p = tmp_path / "Test.SettingsUI.json"
    p.write_text(json.dumps(page_data, indent=2), encoding="utf-8")
    return p


def _one_control_page(**control) -> dict:
    return {"version": 1, "groups": [{"heading": "G", "controls": [control]}]}


def _groups_page(*groups: dict) -> dict:
    return {"version": 1, "groups": list(groups)}


def _group(**fields) -> dict:
    return {"heading": "G", "controls": [{"setting": "appSettings.x"}], **fields}


def _bool_fact(name: str) -> dict:
    return {"name": name, "type": "bool", "shortDesc": name.upper(), "label": name.upper()}


def _rejected(data, match: str, case: str):
    return pytest.param(data, match, id=case)


_DOTTED = r"settingsGroupAccessor\.factName"


@pytest.mark.parametrize(
    ("data", "match"),
    [
        _rejected(
            {**_one_control_page(setting="appSettings.x"), "bogusRootKey": True},
            "bogusRootKey",
            "unknown-root-key",
        ),
        _rejected([{"heading": "G"}], "must be a JSON object", "non-object-root"),
        # A string where a control object belongs must not be treated as per-character keys
        _rejected(
            _groups_page({"heading": "G", "controls": ["appSettings.x"]}),
            "must be a JSON object",
            "non-object-control",
        ),
        _rejected({"version": 1, "groups": 42}, "must be a JSON array", "non-array-groups"),
        # "x" must not be iterated per-character
        _rejected(
            _groups_page({"heading": "G", "controls": "appSettings.x"}),
            "must be a JSON array",
            "string-controls",
        ),
        # Would only blow up later in emit with an AttributeError
        _rejected(
            {"version": 1, "bindings": [1, 2], "groups": []},
            "must be a JSON object",
            "non-object-bindings",
        ),
        # A fact-backed control without a setting would crash emit with a bare IndexError
        _rejected(_one_control_page(label="Oops"), _DOTTED, "missing-setting"),
        # Forgetting the settings group prefix
        _rejected(_one_control_page(setting="operatorIDEU"), "operatorIDEU", "dotless-setting"),
        # Empty path segments or non-ASCII would emit broken fact refs / objectNames
        *(
            _rejected(_one_control_page(setting=setting), _DOTTED, f"malformed-setting-{setting}")
            for setting in ("appSettings..x", "appSettings.x.", ".x", "appSettings.höhe")
        ),
        # A truthy non-object must not reach .get() with an AttributeError
        *(
            _rejected(
                _one_control_page(setting="appSettings.x", **{key: "oops"}),
                key,
                f"non-object-{key}",
            )
            for key in ("enableCheckbox", "button")
        ),
        # Falsy wrong-shaped values must not be silently treated as "absent"
        *(
            _rejected(
                _one_control_page(setting="appSettings.x", enableCheckbox=value),
                "enableCheckbox",
                f"falsy-enableCheckbox-{value!r}",
            )
            for value in ([], "", 0, False)
        ),
        _rejected(_groups_page(_group(showWen="typo")), "showWen", "unknown-group-key"),
        _rejected(
            _one_control_page(setting="appSettings.x", enabelWhen="typo"),
            "enabelWhen",
            "unknown-control-key",
        ),
        _rejected(
            _groups_page({"heading": "G", "properties": {"editable": False}, "controls": []}),
            "component groups",
            "group-properties-without-component",
        ),
        _rejected(
            _groups_page({"component": "MyCustomComponent", "properties": {"id": "other"}}),
            "reserved",
            "group-properties-reserved-name",
        ),
        _rejected(
            _one_control_page(setting="appSettings.x", control="textfield", properties={"a": "b"}),
            "properties",
            "properties-on-non-browse-control",
        ),
        # Property names are emitted verbatim into QML
        _rejected(
            _one_control_page(
                setting="appSettings.x", control="browse", properties={"name filters": "[]"}
            ),
            "valid QML property name",
            "properties-bad-name",
        ),
        # Already emitted by the control template; an override would duplicate the binding
        *(
            _rejected(
                _one_control_page(
                    setting="appSettings.x", control="browse", properties={name: "oops"}
                ),
                "reserved",
                f"properties-reserved-{name}",
            )
            for name in ("id", "objectName", "label", "fact", "enabled")
        ),
        _rejected(
            _one_control_page(
                setting="appSettings.x", control="browse", properties={"nameFilters": ["*.osm"]}
            ),
            "string, boolean, or number",
            "properties-non-primitive",
        ),
        _rejected(
            _groups_page(_group(sectionName='Bad "Section"')),
            "group sectionName",
            "unsafe-section-name",
        ),
        _rejected(
            _groups_page(_group(keywords=["map\\layers"])), "group keyword", "unsafe-keyword"
        ),
        *(
            _rejected(
                _groups_page(_group(heading=f"Bad{char}Heading")),
                "group heading",
                f"unsafe-heading-{name}",
            )
            for name, char in (("quote", '"'), ("backslash", "\\"), ("newline", "\n"))
        ),
        _rejected(
            _one_control_page(setting="appSettings.x", label='A "label"'),
            "control label",
            "unsafe-control-label",
        ),
        _rejected(
            _one_control_page(setting="appSettings.x", placeholder="a\\b"),
            "placeholder",
            "unsafe-placeholder",
        ),
    ],
)
def test_load_page_def_rejects(tmp_path: Path, data, match: str):
    with pytest.raises(ValueError, match=match):
        load_page_def(_make_page_json(tmp_path, data))


@pytest.mark.parametrize(
    ("data", "read", "expected"),
    [
        pytest.param(
            _groups_page(_group(heading="General"), _group(heading="Advanced")),
            lambda page: [group.heading for group in page.groups],
            ["General", "Advanced"],
            id="groups",
        ),
        pytest.param(
            _groups_page(
                _group(
                    controls=[
                        {"setting": "appSettings.x", "label": "My Label", "control": "combobox"},
                        {"setting": "appSettings.y"},
                    ]
                )
            ),
            lambda page: [(c.setting, c.label, c.control) for c in page.groups[0].controls][:2],
            [("appSettings.x", "My Label", "combobox"), ("appSettings.y", "", "")],
            id="controls",
        ),
        pytest.param(
            {
                "version": 1,
                "comment": "root note",
                "groups": [
                    _group(
                        comment="group note",
                        controls=[{"setting": "appSettings.x", "comment": "control note"}],
                    )
                ],
            },
            lambda page: len(page.groups[0].controls),
            1,
            id="comment-keys",
        ),
        pytest.param(
            {"version": 1, "bindings": {"_mgr": "QGroundControl.settingsManager"}, "groups": []},
            lambda page: page.bindings,
            {"_mgr": "QGroundControl.settingsManager"},
            id="bindings",
        ),
        pytest.param(
            _groups_page(
                {"component": "MyCustomComponent", "sectionName": "Custom", "keywords": "a,b"}
            ),
            lambda page: [(g.component, g.sectionName, g.keywords) for g in page.groups],
            [("MyCustomComponent", "Custom", ["a", "b"])],
            id="component-group",
        ),
        pytest.param(
            _groups_page(
                {"component": "MyCustomComponent", "properties": {"editable": False, "rows": 3}}
            ),
            lambda page: page.groups[0].properties,
            {"editable": "false", "rows": "3"},
            id="component-group-properties",
        ),
        pytest.param(
            _groups_page(
                _group(
                    showWhen="someCondition",
                    enableWhen="anotherCondition",
                    controls=[
                        {
                            "setting": "appSettings.x",
                            "showWhen": "ctrl_cond",
                            "enableWhen": "ctrl_en",
                        }
                    ],
                )
            ),
            lambda page: [
                (item.showWhen, item.enableWhen)
                for item in (page.groups[0], page.groups[0].controls[0])
            ],
            [("someCondition", "anotherCondition"), ("ctrl_cond", "ctrl_en")],
            id="showWhen-enableWhen",
        ),
        # JSON booleans/numbers must become QML literals, not Python reprs (True/False)
        pytest.param(
            _one_control_page(
                setting="appSettings.x",
                control="browse",
                properties={"selectFolder": False, "maxCount": 42},
            ),
            lambda page: page.groups[0].controls[0].properties,
            {"selectFolder": "false", "maxCount": "42"},
            id="primitive-properties-coerced",
        ),
        # headingDescription is a QML expression field, emitted raw: quotes allowed
        pytest.param(
            _groups_page(_group(headingDescription='qsTr("Has \\"quotes\\"")')),
            lambda page: page.groups[0].headingDescription,
            'qsTr("Has \\"quotes\\"")',
            id="heading-description-expression",
        ),
        pytest.param(
            _groups_page(
                _group(
                    heading="Fly View (What's Shown)",
                    controls=[{"setting": "appSettings.x", "label": "UI Scale (%)"}],
                )
            ),
            lambda page: page.groups[0].heading,
            "Fly View (What's Shown)",
            id="safe-strings",
        ),
        pytest.param({"version": 1, "groups": []}, lambda page: page.groups, [], id="no-groups"),
    ],
)
def test_load_page_def_reads(tmp_path: Path, data: dict, read, expected):
    assert read(load_page_def(_make_page_json(tmp_path, data))) == expected


def test_non_object_error_repr_truncated():
    # A huge offending value must not balloon the error message
    with pytest.raises(ValueError) as excinfo:
        reject_unknown_keys(["x" * 50] * 100, frozenset(), "control", "Test.json")
    assert len(str(excinfo.value)) < 400
    assert str(excinfo.value).count("...") >= 1


@pytest.mark.parametrize("bad_value", [["safe"], 123, None, {"a": 1}])
def test_qml_safe_string_rejects_non_strings(bad_value: object):
    with pytest.raises(ValueError, match="must be a string"):
        require_qml_safe_string(bad_value, "test field", "test.json")


@pytest.mark.parametrize(
    ("setting", "settings_group", "fact_name"),
    [
        ("appSettings.myFact", "appSettings", "myFact"),
        ("appSettings.nested.fact", "appSettings", "nested.fact"),
    ],
)
def test_control_def_splits_setting(setting: str, settings_group: str, fact_name: str):
    control = ControlDef(setting=setting)
    assert (control.settings_group, control.fact_name) == (settings_group, fact_name)


@pytest.mark.parametrize(
    ("group", "display_name"),
    [
        (GroupDef(heading="My Heading"), "My Heading"),
        (GroupDef(heading="Ignored", sectionName="Override"), "Override"),
    ],
    ids=["heading", "sectionName"],
)
def test_group_def_display_name(group: GroupDef, display_name: str):
    assert group.display_name == display_name


# Settings the emission tests reference, one per generated control type.
_BOOL = "appSettings.enableFeature"
_NUMBER = "appSettings.maxAlt"
_ENUM = "appSettings.colorScheme"
_STRING = "appSettings.savePath"


def _with(*controls: ControlDef, **group) -> list[GroupDef]:
    """One group holding *controls*."""
    return [GroupDef(controls=list(controls), **group)]


def _emits(case: str, groups: list[GroupDef], *present: str, absent: tuple[str, ...] = ()):
    return pytest.param(groups, present, absent, id=case)


@pytest.fixture
def settings_dir(tmp_path: Path) -> Path:
    facts = [
        ("enableFeature", "bool", "Enable", "Enable Feature", {}),
        ("maxAlt", "double", "Max alt", "Maximum Altitude", {}),
        (
            "colorScheme",
            "uint32",
            "Color",
            "Color Scheme",
            {"enumStrings": "Light,Dark", "enumValues": "0,1"},
        ),
        ("savePath", "string", "Save path", "Save Path", {}),
    ]
    return _make_settings_dir(
        tmp_path,
        {
            "App": [
                {"name": name, "type": kind, "shortDesc": short, "label": label, **extra}
                for name, kind, short, label, extra in facts
            ]
        },
    )


@pytest.mark.parametrize(
    ("groups", "present", "absent"),
    [
        _emits(
            "imports-and-root",
            _with(ControlDef(setting=_BOOL), heading="G"),
            "import QtQuick",
            "import QGroundControl.FactControls",
            "import QGroundControl.Controls",
            "SettingsPage {",
        ),
        _emits(
            "bool-checkbox",
            _with(ControlDef(setting=_BOOL)),
            "FactCheckBoxSlider {",
            f"QGroundControl.settingsManager.{_BOOL}",
            'objectName: "settingsCheckBox_enableFeature"',
        ),
        _emits(
            "enum-combobox",
            _with(ControlDef(setting=_ENUM)),
            "LabelledFactComboBox {",
            "indexModel: false",
        ),
        _emits("number-textfield", _with(ControlDef(setting=_NUMBER)), "LabelledFactTextField {"),
        _emits(
            "string-textfield",
            _with(ControlDef(setting=_STRING)),
            'objectName: "settingsTextField_savePath"',
            "_stringFieldWidth",
            absent=("externalError",),
        ),
        _emits(
            "explicit-combobox",
            _with(ControlDef(setting=_NUMBER, control="combobox")),
            "LabelledFactComboBox {",
        ),
        _emits(
            "slider",
            _with(ControlDef(setting=_NUMBER, control="slider")),
            "FactTextFieldSlider {",
        ),
        _emits(
            "scaler",
            _with(ControlDef(setting=_NUMBER, control="scaler")),
            "LabelledFactIncrementer {",
        ),
        _emits(
            "browse",
            _with(ControlDef(setting=_STRING, control="browse")),
            "LabelledFactBrowse {",
        ),
        _emits(
            "browse-properties",
            _with(
                ControlDef(
                    setting=_STRING,
                    control="browse",
                    properties={
                        "selectFolder": "false",
                        "nameFilters": '[ qsTr("OSM (*.osm)") ]',
                    },
                )
            ),
            "selectFolder: false",
            'nameFilters: [ qsTr("OSM (*.osm)") ]',
        ),
        _emits(
            "explicit-label",
            _with(ControlDef(setting=_NUMBER, label="Custom Label")),
            'qsTr("Custom Label")',
        ),
        _emits(
            "heading",
            _with(ControlDef(setting=_BOOL), heading="My Section"),
            'heading: qsTr("My Section")',
        ),
        _emits("no-heading", _with(ControlDef(setting=_BOOL)), absent=("heading:",)),
        _emits(
            "description-hidden-when-it-repeats-the-label",
            _with(ControlDef(setting=_BOOL)),
            f'visible: text !== "" && text !== QGroundControl.settingsManager.{_BOOL}.label',
        ),
        _emits(
            "group-object-name",
            _with(ControlDef(setting=_STRING), heading="EU Vehicle Info"),
            'objectName: "settingsGroup_EUVehicleInfo"',
        ),
        # Quotes, backslashes and other non-identifier characters in a heading must not
        # be able to break out of (or corrupt) the generated QML string literal
        _emits(
            "group-object-name-sanitized",
            _with(ControlDef(setting=_STRING), heading='Say "Hi\\" & <Bye>!'),
            'objectName: "settingsGroup_SayHiBye"',
        ),
        # A ColumnLayout wrapper, so the component's own visible: binding is not overridden
        _emits(
            "component-group",
            [GroupDef(component="MyCustomWidget")],
            "MyCustomWidget {",
            "Layout.fillWidth: true",
            "ColumnLayout {",
            "spacing: 0",
        ),
        _emits(
            "component-group-properties",
            [GroupDef(component="MyCustomWidget", properties={"editable": "false"})],
            "MyCustomWidget {",
            "editable: false",
        ),
        _emits(
            "component-group-showWhen",
            [GroupDef(component="MyCustomWidget", showWhen="someFlag")],
            "ColumnLayout {",
            "(someFlag)",
            "MyCustomWidget {",
        ),
        _emits(
            "component-control-showWhen",
            _with(
                ControlDef(control="component", component="MyWidget", showWhen="featureEnabled"),
                heading="G",
            ),
            "MyWidget {",
            "visible: featureEnabled",
        ),
        _emits(
            "component-control-enableWhen",
            _with(
                ControlDef(control="component", component="MyWidget", enableWhen="isReady"),
                heading="G",
            ),
            "MyWidget {",
            "enabled: isReady",
        ),
        _emits(
            "group-showWhen",
            _with(ControlDef(setting=_BOOL), heading="G", showWhen="someFlag"),
            "(someFlag)",
        ),
        _emits(
            "group-enableWhen",
            _with(ControlDef(setting=_BOOL), heading="G", enableWhen="otherFlag"),
            "enabled: otherFlag",
        ),
        _emits(
            "control-showWhen",
            _with(ControlDef(setting=_BOOL, showWhen="x === 1")),
            "(x === 1)",
            f"{_BOOL}.userVisible",
        ),
        _emits(
            "control-enableWhen",
            _with(ControlDef(setting=_BOOL, enableWhen="enabled_expr")),
            "enabled: enabled_expr",
        ),
        _emits(
            "info",
            _with(
                ControlDef(
                    control="info",
                    label="Log files are saved to",
                    value="logSavePath",
                    showWhen="diskLoggingEnabledValue",
                )
            ),
            "LabelledLabel {",
            'label: qsTr("Log files are saved to")',
            "labelText: logSavePath",
            "visible: diskLoggingEnabledValue",
        ),
        _emits(
            "info-button",
            _with(
                ControlDef(
                    control="info",
                    label="Bytes sent",
                    value="sink.bytesSentDisplay",
                    showWhen="sink && sink.enabled",
                    button=ButtonDef(text="Reset", onClicked="sink.resetBytesSent()"),
                )
            ),
            "RowLayout {",
            "LabelledLabel {",
            'label: qsTr("Bytes sent")',
            "labelText: sink.bytesSentDisplay",
            "QGCButton {",
            'text: qsTr("Reset")',
            "onClicked: sink.resetBytesSent()",
            "visible: sink && sink.enabled",
        ),
        _emits(
            "info-enableWhen",
            _with(
                ControlDef(
                    control="info", label="Info", value="someValue", enableWhen="someCondition"
                )
            ),
            "LabelledLabel {",
            "enabled: someCondition",
        ),
        _emits(
            "section-filter",
            [
                GroupDef(heading="A", controls=[ControlDef(setting=_BOOL)]),
                GroupDef(heading="B", controls=[ControlDef(setting=_NUMBER)]),
            ],
            "sectionFilter === 0",
            "sectionFilter === 1",
        ),
        _emits(
            "missing-placeholder-escaped",
            [GroupDef(heading="G", missing=['Say "hi" to C:\\temp'])],
            'text: qsTr("TODO: Say \\"hi\\" to C:\\\\temp")',
        ),
    ],
)
def test_page_qml(
    settings_dir: Path,
    groups: list[GroupDef],
    present: tuple[str, ...],
    absent: tuple[str, ...],
):
    qml = generate_page_qml(PageDef(groups=groups), settings_dir)
    assert qml.rstrip().endswith("}")
    assert [text for text in present if text not in qml] == []
    assert [text for text in absent if text in qml] == []


@pytest.mark.parametrize(
    ("page_name", "expected"),
    [
        ("Fly View", 'objectName: "settingsPage_FlyView"'),
        ('Fly "View"', 'objectName: "settingsPage_FlyView"'),
        ("", None),
    ],
    ids=["spaces", "quotes", "empty"],
)
def test_page_object_name(settings_dir: Path, page_name: str, expected: str | None):
    page = PageDef(groups=_with(ControlDef(setting=_BOOL), heading="G"))
    qml = generate_page_qml(page, settings_dir, page_name=page_name)
    if expected is None:
        assert 'objectName: "settingsPage_' not in qml
    else:
        assert expected in qml


@pytest.mark.parametrize(
    ("headings", "page_name", "match"),
    [
        # The sanitizer is lossy: distinct headings can collapse to the same objectName,
        # which would make UI test lookups silently match the wrong group.
        (("EU Vehicle Info", "EU-Vehicle Info"), "", "settingsGroup_EUVehicleInfo"),
        # No identifier characters would silently drop the objectName
        (("G",), "中文!", "sanitizes to an empty objectName"),
        (("***",), "", r"\*\*\*"),
    ],
    ids=["duplicate-group", "empty-page-name", "empty-heading"],
)
def test_bad_object_name_rejected(
    settings_dir: Path, headings: tuple[str, ...], page_name: str, match: str
):
    groups = [
        GroupDef(heading=heading, controls=[ControlDef(setting=setting)])
        for heading, setting in zip(headings, (_STRING, _BOOL), strict=False)
    ]
    with pytest.raises(ValueError, match=match):
        generate_page_qml(PageDef(groups=groups), settings_dir, page_name=page_name)


def test_component_control_is_not_wrapped(settings_dir: Path):
    page = PageDef(
        groups=_with(
            ControlDef(setting=_BOOL),
            ControlDef(control="component", component="MyInlineWidget"),
            heading="G",
        )
    )
    lines = [line.strip() for line in generate_page_qml(page, settings_dir).splitlines()]
    idx = lines.index("MyInlineWidget {")
    assert "Layout.fillWidth: true" in lines
    # It is inside the group box already, unlike a component group
    assert "ColumnLayout {" not in lines[idx - 1]


def test_component_control_properties(tmp_path: Path, settings_dir: Path):
    data = _one_control_page(
        control="component",
        component="MyWidget",
        showWhen="featureEnabled",
        properties={"editable": False, "heading": '""'},
    )
    qml = generate_page_qml(load_page_def(_make_page_json(tmp_path, data)), settings_dir)
    assert "visible: featureEnabled" in qml
    assert "editable: false" in qml
    assert 'heading: ""' in qml


def test_properties_end_to_end_json_to_qml(tmp_path: Path, settings_dir: Path):
    # Guards the seam between the loader's coercion and the emitter
    data = _one_control_page(
        setting=_STRING,
        control="browse",
        properties={"selectFolder": False, "nameFilters": '[ qsTr("OSM (*.osm)") ]'},
    )
    qml = generate_page_qml(load_page_def(_make_page_json(tmp_path, data)), settings_dir)
    assert "LabelledFactBrowse {" in qml
    assert "selectFolder: false" in qml
    assert 'nameFilters: [ qsTr("OSM (*.osm)") ]' in qml


def test_info_control_without_show_when(settings_dir: Path):
    page = PageDef(groups=_with(ControlDef(control="info", label="Some info", value="someBinding")))
    qml = generate_page_qml(page, settings_dir)
    assert "visible:" not in qml.split("LabelledLabel {")[1].split("}")[0]


def test_bindings_emitted(settings_dir: Path):
    page = PageDef(
        bindings={"_mgr": "QGroundControl.settingsManager"},
        groups=_with(ControlDef(setting=_BOOL)),
    )
    qml = generate_page_qml(page, settings_dir)
    assert "property var _mgr: QGroundControl.settingsManager" in qml


def test_string_field_width_declared_for_enum_textfield(tmp_path: Path):
    fact = {"name": "s", "type": "string", "enumStrings": "A,B", "enumValues": "a,b"}
    stock_dir = _make_settings_dir(tmp_path, {"App": [fact]})
    page = PageDef(groups=_with(ControlDef(setting="appSettings.s", control="textfield")))
    qml = generate_page_qml(page, stock_dir)
    assert "textFieldPreferredWidth: _stringFieldWidth" in qml
    assert "property real _stringFieldWidth" in qml


def test_layout_fill_width(settings_dir: Path):
    page = PageDef(
        groups=_with(ControlDef(setting=_BOOL), ControlDef(setting=_NUMBER), heading="G")
    )
    qml = generate_page_qml(page, settings_dir)
    assert qml.count("Layout.fillWidth: true") >= 3  # group + 2 controls


def test_info_button_text_escaped(settings_dir: Path):
    button = ButtonDef(text='Run "now"', onClicked="run()")
    page = PageDef(groups=_with(ControlDef(control="info", value="1", button=button), heading="G"))
    qml = generate_page_qml(page, settings_dir, json_context="Test.SettingsUI.json")
    assert 'text: qsTranslate("Test.SettingsUI.json", "Run \\"now\\"")' in qml


@pytest.fixture
def pages_setup(tmp_path: Path) -> Path:
    """Create a SettingsPages.json and minimal page definitions."""
    pages_dir = tmp_path / "pages"
    pages_dir.mkdir()

    # Page definition
    page_def = {
        "version": 1,
        "imports": ["Test.Settings"],
        "bindings": {
            "pageVisible": "advancedMode && !unusedBinding",
            "advancedMode": "QGroundControl.corePlugin.showAdvancedUI",
            "unusedBinding": "QGroundControl.settingsManager.appSettings.y.userVisible",
        },
        "groups": [
            {
                "heading": "Section A",
                "showWhen": "pageVisible",
                "controls": [{"setting": "appSettings.x"}],
            },
            {"heading": "Section B", "controls": [{"setting": "appSettings.y"}]},
            {
                "component": "TestComponent",
                "sectionName": "Section C",
                "showWhen": "advancedMode",
            },
        ],
    }
    (pages_dir / "Test.SettingsUI.json").write_text(json.dumps(page_def), encoding="utf-8")

    # Settings metadata
    settings_dir = pages_dir.parent.parent.parent / "Settings"
    settings_dir.mkdir(parents=True, exist_ok=True)
    meta = {
        "version": 1,
        "fileType": "FactMetaData",
        "QGC.MetaData.Facts": [
            {"name": "x", "type": "bool", "shortDesc": "X", "label": "X"},
            {"name": "y", "type": "bool", "shortDesc": "Y", "label": "Y"},
        ],
    }
    (settings_dir / "App.SettingsGroup.json").write_text(json.dumps(meta), encoding="utf-8")

    # Pages JSON
    pages_json = {
        "version": 1,
        "pages": [
            {
                "name": "Test Page",
                "qml": "TestPage.qml",
                "icon": "qrc:/test.svg",
                "pageDefinition": "Test.SettingsUI.json",
            },
            {"divider": True},
        ],
    }
    pages_path = pages_dir / "SettingsPages.json"
    pages_path.write_text(json.dumps(pages_json), encoding="utf-8")
    return pages_path


_PAGE = {"name": "P", "qml": "P.qml", "icon": "qrc:/p.svg"}


def _write_pages(tmp_path: Path, **root) -> Path:
    path = tmp_path / "SettingsPages.json"
    path.write_text(json.dumps({"version": 1, **root}), encoding="utf-8")
    return path


@pytest.mark.parametrize(
    "expected",
    [
        pytest.param(("ListModel {",), id="list-model"),
        pytest.param(
            (
                'name: qsTranslate("SettingsPages.json", "Test Page")',
                'nameKey: "Test Page"',
                "qrc:/qml/QGroundControl/AppSettings/TestPage.qml",
                "qrc:/test.svg",
            ),
            id="page-entry",
        ),
        pytest.param(('"Divider"',), id="divider"),
        pytest.param(
            (
                'name: qsTranslate("Test.SettingsUI.json", "Section A")',
                'nameKey: "Section A"',
                'name: qsTranslate("Test.SettingsUI.json", "Section B")',
            ),
            id="sections",
        ),
        pytest.param(
            (
                "sections: function()",
                "property QtObject _page0SectionState: QtObject",
                "property var advancedMode: QGroundControl.corePlugin.showAdvancedUI",
                "property bool pageVisible: advancedMode && !unusedBinding",
                "property var unusedBinding: QGroundControl.settingsManager.appSettings.y.userVisible",
                "visible: _page0SectionState._sectionVisibility[0]",
                "(pageVisible) && (QGroundControl.settingsManager.appSettings.x.userVisible)",
                "(QGroundControl.settingsManager.appSettings.y.userVisible)",
                "visible: _page0SectionState._sectionVisibility[2]",
            ),
            id="section-visibility",
        ),
        pytest.param(
            (
                'searchTerms: ["test page section a"',
                'qsTranslate("Test.SettingsUI.json", "Section A")',
            ),
            id="search-terms",
        ),
        pytest.param(("import Test.Settings",), id="page-imports"),
        pytest.param(("return true",), id="page-visible-default"),
    ],
)
def test_pages_model_qml(pages_setup: Path, expected: tuple[str, ...]):
    qml = generate_pages_model_qml(pages_setup)
    assert qml.rstrip().endswith("}")
    assert [text for text in expected if text not in qml] == []


@pytest.mark.parametrize(
    ("root", "expected"),
    [
        pytest.param(
            {"pages": [{**_PAGE, "visible": "QGroundControl.someFlag"}]},
            "QGroundControl.someFlag",
            id="page-visible-expression",
        ),
        pytest.param(
            {"comment": "root note", "pages": [{**_PAGE, "comment": "entry note"}]},
            'nameKey: "P"',
            id="comment-keys",
        ),
    ],
)
def test_pages_model_accepts(tmp_path: Path, root: dict, expected: str):
    assert expected in generate_pages_model_qml(_write_pages(tmp_path, **root))


@pytest.mark.parametrize(
    ("root", "match"),
    [
        pytest.param(
            {"bogusRootKey": True, "pages": [_PAGE]}, "bogusRootKey", id="unknown-root-key"
        ),
        pytest.param(
            {"pages": [{**_PAGE, "vissible": "typo"}]}, "vissible", id="unknown-entry-key"
        ),
        # "oops" must not be iterated per-character
        pytest.param({"pages": "oops"}, "must be a JSON array", id="non-array-pages"),
        *(
            pytest.param(
                {"pages": [{**_PAGE, field: f'bad"{field}'}]},
                f"page {field}",
                id=f"unsafe-{field}",
            )
            for field in ("name", "url", "icon")
        ),
    ],
)
def test_pages_model_rejects(tmp_path: Path, root: dict, match: str):
    with pytest.raises(ValueError, match=match):
        generate_pages_model_qml(_write_pages(tmp_path, **root))


class TestRealPageDefinitions:
    """Test against the real QGC page definition files."""

    @pytest.fixture
    def repo_root(self) -> Path:
        return REPO_ROOT

    def test_all_page_defs_load(self, repo_root: Path):
        pages_dir = repo_root / "src" / "AppSettings" / "pages"
        json_files = list(pages_dir.glob("*.SettingsUI.json"))
        assert len(json_files) > 0, "No page definition files found"
        for json_file in json_files:
            page = load_page_def(json_file)
            assert isinstance(page, PageDef), f"Failed to load {json_file.name}"

    def test_all_page_defs_generate(self, repo_root: Path):
        pages_dir = repo_root / "src" / "AppSettings" / "pages"
        settings_dir = repo_root / "src" / "Settings"
        json_files = list(pages_dir.glob("*.SettingsUI.json"))
        for json_file in json_files:
            page = load_page_def(json_file)
            qml = generate_page_qml(page, settings_dir)
            assert "SettingsPage {" in qml, f"Generation failed for {json_file.name}"

    def test_cpp_defined_units_settings(self, repo_root: Path):
        # Units.SettingsGroup.json is empty; its facts are declared in UnitsSettings.cc
        settings_dir = repo_root / "src" / "Settings"
        page = PageDef(
            groups=[
                GroupDef(
                    heading="Units",
                    controls=[ControlDef(setting="unitsSettings.speedUnits", control="combobox")],
                )
            ]
        )
        assert "LabelledFactComboBox {" in generate_page_qml(page, settings_dir)

    def test_viewer3d_page(self, repo_root: Path):
        pages_dir = repo_root / "src" / "AppSettings" / "pages"
        settings_dir = repo_root / "src" / "Settings"
        page = load_page_def(pages_dir / "Viewer3D.SettingsUI.json")
        qml = generate_page_qml(page, settings_dir)
        assert 'heading: qsTr("General")' in qml
        assert 'heading: qsTr("Data")' in qml
        assert "viewer3DSettings.enabled" in qml
        # osmFilePath browse control: properties from the JSON must survive to QML
        assert "LabelledFactBrowse {" in qml
        assert "selectFolder: false" in qml
        assert "nameFilters:" in qml

    def test_pages_model_generates(self, repo_root: Path):
        pages_path = repo_root / "src" / "AppSettings" / "pages" / "SettingsPages.json"
        qml = generate_pages_model_qml(pages_path)
        assert "ListModel {" in qml
        assert "General" in qml

    def test_rtk_corrections_controls(self, repo_root: Path):
        pages_dir = repo_root / "src" / "AppSettings" / "pages"
        settings_dir = repo_root / "src" / "Settings"
        page = load_page_def(pages_dir / "RTKCorrections.SettingsUI.json")
        qml = generate_page_qml(page, settings_dir)
        components = {group.component for group in page.groups if group.component}
        assert components == {
            "CorrectionsStatus",
            "NTRIPConnectionStatus",
            "NTRIPSavedCasters",
            "NTRIPMountpointBrowser",
        }
        for name in (
            "correctionSource",
            "correctionVehicles",
            "rtcmUdpInputEnabled",
            "rtcmUdpInputPort",
            "rtcmUdpOutputEnabled",
            "rtcmUdpOutputAddress",
            "rtcmUdpOutputPort",
        ):
            assert f"gpsCorrectionSettings.{name}" in qml
            assert f"ntripSettings.{name}" not in qml
        assert "ntripUdp" not in qml
        assert 'heading: qsTr("UDP Forwarding")' in qml
        assert "gpsCorrectionSettings.userVisible" in qml
        # The generated NTRIP groups hide with the NTRIP settings group, as its hand-written panels do.
        assert qml.count("(QGroundControl.settingsManager.ntripSettings.userVisible)") == 3
        assert "ntripSettings.ntripRequireVehicle" in qml
        assert "NTRIPPasswordField" in qml
        assert "correctionSourceInstance" not in qml
        assert "injectLocalReceiver" not in qml

    def test_gnss_receiver_page(self, repo_root: Path):
        pages_dir = repo_root / "src" / "AppSettings" / "pages"
        receiver = load_page_def(pages_dir / "GNSSReceiver.SettingsUI.json")
        assert [group.component for group in receiver.groups] == [
            "GPSReceiverStatus",
            "GPSReceiverSettings",
            "GPSPositionReceiver",
            "GcsPositionStatus",
        ]
        # The status section says so when no receiver is connected instead of showing an empty page.
        assert receiver.groups[0].properties == {"showWhenDisconnected": "true"}
        # Only the receiver page edits the GCS position source.
        comm_links = load_page_def(pages_dir / "CommLinks.SettingsUI.json")
        assert "GcsPositionStatus" not in {group.component for group in comm_links.groups}
        # Remote ID shows the position Live GNSS sends, read-only, as rows of its location section, and the
        # fixed coordinates only for a fixed location.
        remote_id = load_page_def(pages_dir / "RemoteID.SettingsUI.json")
        assert "GcsPositionStatus" not in {group.component for group in remote_id.groups}
        location = next(
            group for group in remote_id.groups if group.heading == "GroundStation Location"
        )
        gcs = next(
            control for control in location.controls if control.component == "GcsPositionStatus"
        )
        assert gcs.showWhen == "locationIsLive" and "locationIsLive" in remote_id.bindings
        assert gcs.properties == {"sourceEditable": "false", "heading": '""', "showBorder": "false"}
        fixed = [control for control in location.controls if control.setting.endswith("Fixed")]
        assert [control.showWhen for control in fixed] == ["locationIsFixed"] * 3


def test_cli_preserves_unchanged_output_timestamps(tmp_path: Path, monkeypatch) -> None:
    output_dir = tmp_path / "generated"
    pages_dir = tmp_path / "pages"
    pages_dir.mkdir()
    page_definition = {
        "version": 1,
        "groups": [{"heading": "General", "controls": [{"setting": "appSettings.x"}]}],
    }
    _make_page_json(pages_dir, page_definition)
    (pages_dir / "SettingsPages.json").write_text(
        json.dumps(
            {
                "version": 1,
                "pages": [
                    {
                        "name": "Test Page",
                        "qml": "TestPage.qml",
                        "icon": "qrc:/test.svg",
                        "pageDefinition": "Test.SettingsUI.json",
                    }
                ],
            }
        ),
        encoding="utf-8",
    )
    settings_dir = _make_settings_dir(
        tmp_path,
        {"App": [_bool_fact("x")]},
    )
    monkeypatch.setattr(settings_generator, "PAGES_DIR", pages_dir)
    monkeypatch.setattr(settings_generator, "SETTINGS_DIR", settings_dir)
    monkeypatch.setattr(
        sys,
        "argv",
        ["generate_pages", "--output-dir", str(output_dir)],
    )

    assert settings_generator.main() == 0
    timestamps = {path.name: path.stat().st_mtime_ns for path in output_dir.glob("*.qml")}
    assert settings_generator.main() == 0

    assert timestamps
    assert timestamps == {path.name: path.stat().st_mtime_ns for path in output_dir.glob("*.qml")}


@pytest.fixture
def stock_setup(tmp_path: Path) -> tuple[Path, Path]:
    """Stock pages dir with Alpha/Beta pages plus an empty custom overlay dir."""
    pages_dir = tmp_path / "pages"
    pages_dir.mkdir()
    page_def = {
        "version": 1,
        "groups": [{"heading": "Stock Section", "controls": [{"setting": "appSettings.x"}]}],
    }
    (pages_dir / "Alpha.SettingsUI.json").write_text(json.dumps(page_def), encoding="utf-8")
    (pages_dir / "Beta.SettingsUI.json").write_text(json.dumps(page_def), encoding="utf-8")
    pages_json = {
        "version": 1,
        "pages": [
            {
                "name": "Alpha",
                "qml": "Alpha.qml",
                "icon": "qrc:/alpha.svg",
                "pageDefinition": "Alpha.SettingsUI.json",
            },
            {"divider": True},
            {
                "name": "Beta",
                "qml": "Beta.qml",
                "icon": "qrc:/beta.svg",
                "pageDefinition": "Beta.SettingsUI.json",
            },
        ],
    }
    pages_path = pages_dir / "SettingsPages.json"
    pages_path.write_text(json.dumps(pages_json), encoding="utf-8")
    custom_dir = tmp_path / "custom_pages"
    custom_dir.mkdir()
    return pages_path, custom_dir


def _write_overlay(custom_dir: Path, pages: list[dict]) -> None:
    overlay = {"version": 1, "pages": pages}
    (custom_dir / "SettingsPages.json").write_text(json.dumps(overlay), encoding="utf-8")


def _gamma_entry(custom_dir: Path, **extra) -> dict:
    page_def = {
        "version": 1,
        "groups": [{"heading": "Custom Section", "controls": [{"setting": "appSettings.x"}]}],
    }
    (custom_dir / "Gamma.SettingsUI.json").write_text(json.dumps(page_def), encoding="utf-8")
    return {
        "name": "Gamma",
        "qml": "Gamma.qml",
        "icon": "qrc:/gamma.svg",
        "pageDefinition": "Gamma.SettingsUI.json",
        **extra,
    }


_DELTA = {
    "name": "Delta",
    "qml": "Delta.qml",
    "icon": "qrc:/delta.svg",
    "pageDefinition": "Gamma.SettingsUI.json",
    "insertAfter": "Alpha",
}
_ALPHA = {
    "name": "Alpha",
    "qml": "Alpha.qml",
    "icon": "qrc:/alpha.svg",
    "pageDefinition": "Alpha.SettingsUI.json",
}


# Each case builds its overlay entries from gamma(**extra), a new page with its definition.
@pytest.mark.parametrize(
    ("entries", "order", "absent"),
    [
        pytest.param(None, ("Alpha", "Beta"), (), id="no-overlay-file"),
        pytest.param(lambda gamma: [gamma()], ("Alpha", "Beta", "Gamma"), (), id="append"),
        pytest.param(
            lambda gamma: [gamma(insertAfter="Alpha")],
            ("Alpha", "Gamma", "Beta"),
            (),
            id="insert-after",
        ),
        pytest.param(
            lambda gamma: [gamma(insertBefore="Alpha")],
            ("Gamma", "Alpha", "Beta"),
            (),
            id="insert-before",
        ),
        pytest.param(
            lambda gamma: [gamma(insertAfter="Alpha"), _DELTA],
            ("Alpha", "Gamma", "Delta", "Beta"),
            (),
            id="same-anchor-keeps-order",
        ),
        pytest.param(lambda gamma: [{"remove": "Beta"}], ("Alpha",), ("Beta",), id="remove"),
    ],
)
def test_overlay_page_order(
    stock_setup: tuple[Path, Path], entries, order: tuple[str, ...], absent: tuple[str, ...]
):
    pages_path, custom_dir = stock_setup
    if entries is not None:
        _write_overlay(custom_dir, entries(functools.partial(_gamma_entry, custom_dir)))
    qml = generate_pages_model_qml(pages_path, custom_pages_dir=custom_dir)
    positions = [qml.index(f'nameKey: "{name}"') for name in order]
    assert positions == sorted(positions)
    assert all(f'nameKey: "{name}"' not in qml for name in absent)
    if "Gamma" in order:
        assert 'qsTranslate("Gamma.SettingsUI.json", "Custom Section")' in qml


@pytest.mark.parametrize(
    ("entries", "match"),
    [
        pytest.param(lambda gamma: [gamma(qml=0)], "'qml'", id="non-string-qml"),
        pytest.param(
            lambda gamma: [gamma(pageDefinition=[])],
            "'pageDefinition'",
            id="non-string-pageDefinition",
        ),
        pytest.param(
            lambda gamma: [gamma(qml="sub\\Gamma.qml")], "bare file name", id="backslash-qml"
        ),
        pytest.param(lambda gamma: [gamma(qml="./Gamma.qml")], "bare file name", id="qml-path"),
        pytest.param(
            lambda gamma: [{"remove": "Nonexistent"}], "Nonexistent", id="remove-unknown-page"
        ),
        pytest.param(
            lambda gamma: [gamma(insertAfter="Nonexistent")],
            "Nonexistent",
            id="insert-after-unknown",
        ),
        pytest.param(
            lambda gamma: [gamma(insertAfter="Alpha", insertBefore="Beta")],
            "insertAfter",
            id="both-position-keys",
        ),
        pytest.param(
            lambda gamma: [{**_ALPHA, "insertAfter": "Beta"}],
            "replace",
            id="replace-with-position-key",
        ),
        pytest.param(
            lambda gamma: [{"remove": "Beta", "icon": "qrc:/x.svg"}],
            "remove",
            id="remove-with-extra-keys",
        ),
        pytest.param(
            lambda gamma: [{k: v for k, v in gamma().items() if k != "name"}],
            "'name'",
            id="missing-name",
        ),
        pytest.param(lambda gamma: [gamma(insertAfter="")], "insertAfter", id="empty-position"),
        pytest.param(
            lambda gamma: [gamma(insertBefore=1)], "insertBefore", id="non-string-position"
        ),
        pytest.param(
            lambda gamma: [gamma(qml="alpha.qml")],
            re.escape("alpha.qml"),
            id="case-insensitive-duplicate-qml",
        ),
        pytest.param(
            lambda gamma: [gamma(qml="settingsPagesModel.qml")],
            re.escape("SettingsPagesModel.qml"),
            id="reserved-model-qml-name",
        ),
        pytest.param(
            lambda gamma: [gamma(qml="Alpha.qml")], re.escape("Alpha.qml"), id="duplicate-qml"
        ),
        pytest.param(lambda gamma: [gamma(bogusKey=True)], "bogusKey", id="unknown-key"),
    ],
)
def test_overlay_rejects(stock_setup: tuple[Path, Path], entries, match: str):
    pages_path, custom_dir = stock_setup
    _write_overlay(custom_dir, entries(functools.partial(_gamma_entry, custom_dir)))
    with pytest.raises(ValueError, match=match):
        generate_pages_model_qml(pages_path, custom_pages_dir=custom_dir)


def test_replace_page_keeps_position(stock_setup: tuple[Path, Path]):
    pages_path, custom_dir = stock_setup
    page_def = {
        "version": 1,
        "groups": [{"heading": "Replaced Section", "controls": [{"setting": "appSettings.x"}]}],
    }
    (custom_dir / "AlphaCustom.SettingsUI.json").write_text(json.dumps(page_def), encoding="utf-8")
    _write_overlay(
        custom_dir,
        [
            {
                "name": "Alpha",
                "qml": "Alpha.qml",
                "icon": "qrc:/alpha-custom.svg",
                "pageDefinition": "AlphaCustom.SettingsUI.json",
            }
        ],
    )
    qml = generate_pages_model_qml(pages_path, custom_pages_dir=custom_dir)
    assert qml.count('nameKey: "Alpha"') == 1
    assert "qrc:/alpha-custom.svg" in qml
    assert "Replaced Section" in qml
    assert qml.index('nameKey: "Alpha"') < qml.index('nameKey: "Beta"')


def test_custom_page_def_shadows_stock(stock_setup: tuple[Path, Path]):
    pages_path, custom_dir = stock_setup
    page_def = {
        "version": 1,
        "groups": [{"heading": "Shadowed Section", "controls": [{"setting": "appSettings.x"}]}],
    }
    (custom_dir / "Alpha.SettingsUI.json").write_text(json.dumps(page_def), encoding="utf-8")
    qml = generate_pages_model_qml(pages_path, custom_pages_dir=custom_dir)
    assert "Shadowed Section" in qml
    assert "Stock Section" not in qml.split('nameKey: "Beta"')[0]


def test_duplicate_qml_error_names_overlay_file(stock_setup: tuple[Path, Path]):
    pages_path, custom_dir = stock_setup
    _write_overlay(custom_dir, [_gamma_entry(custom_dir, qml="Alpha.qml")])
    with pytest.raises(ValueError, match=re.escape(str(custom_dir / "SettingsPages.json"))):
        generate_pages_model_qml(pages_path, custom_pages_dir=custom_dir)


def test_overlay_keys_rejected_in_stock_file(stock_setup: tuple[Path, Path]):
    pages_path, _ = stock_setup
    data = json.loads(pages_path.read_text(encoding="utf-8"))
    data["pages"][0]["insertAfter"] = "Beta"
    pages_path.write_text(json.dumps(data), encoding="utf-8")
    with pytest.raises(ValueError, match="insertAfter"):
        generate_pages_model_qml(pages_path)


def test_cli_list_outputs(stock_setup: tuple[Path, Path], tmp_path: Path, monkeypatch, capsys):
    pages_path, custom_dir = stock_setup
    _write_overlay(custom_dir, [_gamma_entry(custom_dir), {"remove": "Beta"}])
    settings_dir = _make_settings_dir(
        tmp_path,
        {"App": [_bool_fact("x")]},
    )
    monkeypatch.setattr(settings_generator, "PAGES_DIR", pages_path.parent)
    monkeypatch.setattr(settings_generator, "SETTINGS_DIR", settings_dir)
    monkeypatch.setattr(
        sys,
        "argv",
        ["generate_pages", "--list-outputs", "--custom-pages-dir", str(custom_dir)],
    )
    assert settings_generator.main() == 0
    lines = capsys.readouterr().out.strip().splitlines()
    assert lines == ["Alpha.qml", "Gamma.qml", "SettingsPagesModel.qml"]


def test_cli_missing_page_definition_fatal(stock_setup: tuple[Path, Path], monkeypatch, capsys):
    pages_path, custom_dir = stock_setup
    entry = _gamma_entry(custom_dir)
    (custom_dir / "Gamma.SettingsUI.json").unlink()
    _write_overlay(custom_dir, [entry])
    monkeypatch.setattr(settings_generator, "PAGES_DIR", pages_path.parent)
    monkeypatch.setattr(
        sys,
        "argv",
        ["generate_pages", "--list-outputs", "--custom-pages-dir", str(custom_dir)],
    )
    assert settings_generator.main() != 0
    assert "Gamma.SettingsUI.json" in capsys.readouterr().err


def test_cli_collision_rejected_without_generated_pages(
    stock_setup: tuple[Path, Path], tmp_path: Path, monkeypatch
):
    """Accessor collisions must fail configure even when no generated page needs metadata."""
    pages_path, custom_dir = stock_setup
    _write_overlay(custom_dir, [{"remove": "Alpha"}, {"remove": "Beta"}])
    settings_dir = _make_settings_dir(tmp_path, {"App": [_bool_fact("x")]})
    (settings_dir / "SettingsManager.h").write_text(
        "Q_PROPERTY(QObject *appSettings READ appSettings CONSTANT)\n", encoding="utf-8"
    )
    custom_settings_root = tmp_path / "custom_settings"
    custom_settings_root.mkdir()
    custom_settings_dir = _make_settings_dir(
        custom_settings_root,
        {"App": [_bool_fact("z")]},
    )
    monkeypatch.setattr(settings_generator, "PAGES_DIR", pages_path.parent)
    monkeypatch.setattr(settings_generator, "SETTINGS_DIR", settings_dir)
    monkeypatch.setattr(
        sys,
        "argv",
        [
            "generate_pages",
            "--list-outputs",
            "--custom-pages-dir",
            str(custom_dir),
            "--custom-settings-dir",
            str(custom_settings_dir),
        ],
    )
    with pytest.raises(ValueError, match="appSettings"):
        settings_generator.main()


def test_cli_generates_custom_page(stock_setup: tuple[Path, Path], tmp_path: Path, monkeypatch):
    pages_path, custom_dir = stock_setup
    _write_overlay(custom_dir, [_gamma_entry(custom_dir)])
    settings_dir = _make_settings_dir(
        tmp_path,
        {"App": [_bool_fact("x")]},
    )
    output_dir = tmp_path / "generated"
    monkeypatch.setattr(settings_generator, "PAGES_DIR", pages_path.parent)
    monkeypatch.setattr(settings_generator, "SETTINGS_DIR", settings_dir)
    monkeypatch.setattr(
        sys,
        "argv",
        [
            "generate_pages",
            "--output-dir",
            str(output_dir),
            "--custom-pages-dir",
            str(custom_dir),
        ],
    )
    assert settings_generator.main() == 0
    generated = sorted(p.name for p in output_dir.glob("*.qml"))
    assert generated == ["Alpha.qml", "Beta.qml", "Gamma.qml", "SettingsPagesModel.qml"]
    assert "Custom Section" in (output_dir / "Gamma.qml").read_text(encoding="utf-8")


class TestStockSettingsMetadata:
    """Stock SettingsGroup.json files validated against SettingsManager.h."""

    @staticmethod
    def _stock_dir(tmp_path: Path, stems: list[str]) -> Path:
        stock_dir = _make_settings_dir(tmp_path, {stem: [_bool_fact("x")] for stem in stems})
        (stock_dir / "SettingsManager.h").write_text(
            "Q_PROPERTY(QObject *appSettings READ appSettings CONSTANT)\n", encoding="utf-8"
        )
        return stock_dir

    def test_per_instance_group_skipped_silently(self, tmp_path: Path, capsys):
        metadata = load_settings_metadata(self._stock_dir(tmp_path, ["App", "Joystick"]))
        assert "appSettings.x" in metadata
        assert "joystickSettings.x" not in metadata
        assert capsys.readouterr().err == ""

    def test_unmatched_group_rejected(self, tmp_path: Path):
        with pytest.raises(ValueError, match="'bogusSettings' but no matching Q_PROPERTY"):
            load_settings_metadata(self._stock_dir(tmp_path, ["App", "Bogus"]))

    def test_unknown_setting_rejected(self, tmp_path: Path):
        stock_dir = self._stock_dir(tmp_path, ["App"])
        with pytest.raises(ValueError, match=re.escape("appSettings.missing")):
            get_fact_type("appSettings.missing", stock_dir)

    def test_page_with_unknown_setting_rejected(self, tmp_path: Path):
        stock_dir = self._stock_dir(tmp_path, ["App"])
        page = PageDef(
            groups=[
                GroupDef(
                    heading="G",
                    controls=[ControlDef(setting="appSettings.missing", control="checkbox")],
                )
            ]
        )
        with pytest.raises(ValueError, match=re.escape("appSettings.missing")):
            generate_page_qml(page, stock_dir)

    def test_unknown_setting_after_string_field_rejected(self, tmp_path: Path):
        string_fact = {"name": "s", "type": "string", "shortDesc": "S", "label": "S"}
        stock_dir = _make_settings_dir(tmp_path, {"App": [string_fact]})
        page = PageDef(
            groups=[
                GroupDef(
                    heading="G",
                    controls=[
                        ControlDef(setting="appSettings.s"),
                        ControlDef(setting="appSettings.missing", control="checkbox"),
                    ],
                )
            ]
        )
        with pytest.raises(ValueError, match=re.escape("appSettings.missing")):
            generate_page_qml(page, stock_dir)

    def test_cpp_defined_setting_requires_explicit_control(self, tmp_path: Path):
        stock_dir = self._stock_dir(tmp_path, ["App"])
        (stock_dir / "AppSettings.cc").write_text(
            "DECLARE_SETTINGSFACT_NO_FUNC(AppSettings, cppOnly)\n", encoding="utf-8"
        )
        page = PageDef(
            groups=[GroupDef(heading="G", controls=[ControlDef(setting="appSettings.cppOnly")])]
        )
        with pytest.raises(ValueError, match=r"'appSettings\.cppOnly' is C\+\+-defined"):
            generate_page_qml(page, stock_dir)

    def test_page_with_component_control_needs_no_metadata(self, tmp_path: Path):
        stock_dir = self._stock_dir(tmp_path, ["App"])
        page = PageDef(
            groups=[
                GroupDef(
                    heading="G", controls=[ControlDef(control="component", component="Foo.qml")]
                )
            ]
        )
        assert "Foo.qml" in generate_page_qml(page, stock_dir)


class TestCustomSettingsMetadata:
    """Custom-build SettingsGroup.json metadata directories."""

    @staticmethod
    def _dirs(tmp_path: Path, custom_stem: str) -> tuple[Path, Path]:
        """A stock dir with fact App.x and a custom one with fact <custom_stem>.z."""
        stock_dir = _make_settings_dir(tmp_path, {"App": [_bool_fact("x")]})
        custom_root = tmp_path / "custom"
        custom_root.mkdir()
        return stock_dir, _make_settings_dir(custom_root, {custom_stem: [_bool_fact("z")]})

    def test_custom_accessor_fact_type(self, tmp_path: Path):
        stock_dir, custom_dir = self._dirs(tmp_path, "Custom")
        assert get_fact_type("customSettings.z", (stock_dir, custom_dir)) == "bool"
        assert get_fact_type("appSettings.x", (stock_dir, custom_dir)) == "bool"

    def test_page_generation_with_custom_accessor(self, tmp_path: Path):
        stock_dir, custom_dir = self._dirs(tmp_path, "Custom")
        page = PageDef(
            groups=[
                GroupDef(heading="G", controls=[ControlDef(setting="customSettings.z")]),
            ]
        )
        qml = generate_page_qml(page, (stock_dir, custom_dir))
        assert "FactCheckBoxSlider" in qml
        assert "QGroundControl.settingsManager.customSettings.z" in qml

    def test_missing_accessor_header_warns_for_custom_dir(self, tmp_path: Path, capsys):
        stock_dir, custom_dir = self._dirs(tmp_path, "Custom")
        load_settings_metadata((stock_dir, custom_dir))
        assert "collision checking is disabled" in capsys.readouterr().err

    def test_custom_accessor_invalid_qml_identifier_rejected(self, tmp_path: Path):
        stock_dir, custom_dir = self._dirs(tmp_path, "3D")
        with pytest.raises(ValueError, match="3DSettings"):
            load_settings_metadata((stock_dir, custom_dir))

    def test_custom_accessor_collision_rejected(self, tmp_path: Path):
        stock_dir, custom_dir = self._dirs(tmp_path, "App")
        (stock_dir / "SettingsManager.h").write_text(
            "Q_PROPERTY(QObject *appSettings READ appSettings CONSTANT)\n", encoding="utf-8"
        )
        with pytest.raises(ValueError, match="appSettings"):
            load_settings_metadata((stock_dir, custom_dir))

    def test_duplicate_derived_custom_accessor_rejected(self, tmp_path: Path):
        stock_dir = _make_settings_dir(tmp_path, {"App": [_bool_fact("x")]})
        # Two dirs: ABC/Abc as sibling files would collide on case-insensitive filesystems
        dirs = []
        for sub, stem in (("custom1", "ABC"), ("custom2", "Abc")):
            root = tmp_path / sub
            root.mkdir()
            dirs.append(_make_settings_dir(root, {stem: [_bool_fact("z")]}))
        with pytest.raises(ValueError, match="abcSettings"):
            load_settings_metadata((stock_dir, *dirs))
