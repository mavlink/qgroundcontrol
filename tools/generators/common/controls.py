"""Control definitions and rendering for the QML settings page generator.

Each ``render_*`` function takes a *fact_ref* QML expression, structural
parameters from the JSON definition, and an *indent* string.  It returns a
ready-to-insert block of QML lines.
"""

from __future__ import annotations

import json
from dataclasses import dataclass

from .validation import clamped_repr


def _require_object(data: object, key: str) -> dict:
    """Nested control fields must be JSON objects; a clear schema error beats an
    AttributeError from .get() on a string."""
    if not isinstance(data, dict):
        raise ValueError(
            f"'{key}' must be a JSON object, got {type(data).__name__}: {clamped_repr(data)}"
        )

    return data


def _string(data: dict, key: str) -> str:
    value = data.get(key, "")
    if not isinstance(value, str):
        raise ValueError(f"'{key}' must be a string, got {clamped_repr(value)}")
    return value


# --------------------------------------------------------------------------- #
# Shared data fragments — callers compose these into their own ControlDef
# --------------------------------------------------------------------------- #


@dataclass
class EnableCheckboxDef:
    """Optional enable/disable checkbox on a slider control."""

    checked: str = ""  # QML expression for checkbox state
    onClicked: str = ""  # QML expression executed when toggled


@dataclass
class ButtonDef:
    """Optional button adjacent to a control."""

    text: str = ""
    onClicked: str = ""
    enabled: str = ""


@dataclass
class BaseControlDef:
    """Fields the renderers here use, for a control definition to extend."""

    setting: str = ""  # settings path, e.g. "flyViewSettings.showObstacleDistanceOverlay"
    label: str = ""
    control: str = ""  # combobox | textfield | checkbox | slider | ... (auto-detected if empty)
    showWhen: str = ""
    enableWhen: str = ""
    component: str = ""  # escape hatch: inline hand-written QML component
    enableCheckbox: EnableCheckboxDef | None = None
    button: ButtonDef | None = None


# --------------------------------------------------------------------------- #
# Rendering helpers
# --------------------------------------------------------------------------- #


def qml_string(text: str) -> str:
    """Return *text* as a quoted, escaped QML string literal."""
    return json.dumps(text, ensure_ascii=False)


def qml_tr(text: str, context: str = "") -> str:
    """Return a QML translation call for *text*.

    When *context* is non-empty the result is ``qsTranslate("ctx", "text")``
    which uses an explicit translation context (the JSON filename).  When empty
    the result is the standard ``qsTr("text")`` which derives context from the
    QML filename.
    """
    if context:
        return f"qsTranslate({qml_string(context)}, {qml_string(text)})"
    return f"qsTr({qml_string(text)})"


def render_slider(
    fact_ref: str,
    indent: str,
    *,
    label: str = "",
    enable_checkbox: EnableCheckboxDef | None = None,
    button: ButtonDef | None = None,
    enable_when: str = "",
    allow_using_min_max: bool = False,
    slider_min: str = "",
    slider_max: str = "",
    tr_context: str = "",
) -> str:
    """Render a ``FactTextFieldSlider``, optionally with enable checkbox and button."""
    label_line = f"    label: {qml_tr(label, tr_context)}" if label else "    label: fact.label"
    inner_indent = indent
    has_button = button is not None and button.text
    if has_button:
        inner_indent = indent + "    "

    lines: list[str] = []
    if has_button:
        lines.append(f"{indent}RowLayout {{")
        lines.append(f"{indent}    Layout.fillWidth: true")
        lines.append(f"{indent}    spacing: ScreenTools.defaultFontPixelWidth")

    lines.append(f"{inner_indent}FactTextFieldSlider {{")
    lines.append(f"{inner_indent}    Layout.fillWidth: true")
    lines.append(f"{inner_indent}{label_line}")
    lines.append(f"{inner_indent}    fact: {fact_ref}")

    if allow_using_min_max:
        lines.append(f"{inner_indent}    allowUsingMinMax: true")

    if slider_min:
        lines.append(f"{inner_indent}    sliderMin: {slider_min}")
    if slider_max:
        lines.append(f"{inner_indent}    sliderMax: {slider_max}")

    if enable_checkbox:
        lines.append(f"{inner_indent}    showEnableCheckbox: true")
        if enable_checkbox.checked:
            lines.append(f"{inner_indent}    enableCheckBoxChecked: {enable_checkbox.checked}")
        if enable_checkbox.onClicked:
            lines.append(f"{inner_indent}    onEnableCheckboxClicked: {enable_checkbox.onClicked}")

    if enable_when:
        lines.append(f"{inner_indent}    enabled: {enable_when}")

    lines.append(f"{inner_indent}}}")

    if has_button:
        assert button is not None
        lines.append(f"{inner_indent}QGCButton {{")
        lines.append(f"{inner_indent}    text: {qml_tr(button.text, tr_context)}")
        lines.append(f"{inner_indent}    onClicked: {button.onClicked}")
        if button.enabled:
            lines.append(f"{inner_indent}    enabled: {button.enabled}")
        lines.append(f"{inner_indent}}}")
        lines.append(f"{indent}}}")

    return "\n".join(lines)


def render_checkbox(
    fact_ref: str,
    indent: str,
    *,
    label: str = "",
    enable_when: str = "",
    label_property: str = "text",
    label_source: str = "fact.label",
    qml_type: str = "FactCheckBox",
    tr_context: str = "",
    object_name: str = "",
) -> str:
    """Render a ``FactCheckBox`` (or variant like ``FactCheckBoxSlider``)."""
    label_line = (
        f"    {label_property}: {qml_tr(label, tr_context)}"
        if label
        else f"    {label_property}: {label_source}"
    )
    lines = [f"{indent}{qml_type} {{"]
    if object_name:
        lines.append(f"{indent}    objectName: {qml_string(object_name)}")
    lines.extend(
        [
            f"{indent}    Layout.fillWidth: true",
            f"{indent}{label_line}",
            f"{indent}    fact: {fact_ref}",
        ]
    )
    if enable_when:
        lines.append(f"{indent}    enabled: {enable_when}")
    lines.append(f"{indent}}}")
    return "\n".join(lines)


def render_combobox(
    fact_ref: str,
    indent: str,
    *,
    label: str = "",
    enable_when: str = "",
    label_source: str = "fact.label",
    qml_type: str = "FactComboBox",
    combo_preferred_width: str = "",
    tr_context: str = "",
) -> str:
    """Render a ``FactComboBox`` (or ``LabelledFactComboBox``)."""
    if qml_type == "LabelledFactComboBox":
        label_line = (
            f"    label: {qml_tr(label, tr_context)}" if label else f"    label: {label_source}"
        )
    else:
        label_line = None

    lines = [f"{indent}{qml_type} {{"]
    if label_line:
        lines.append(f"{indent}{label_line}")
    lines.append(f"{indent}    Layout.fillWidth: true")
    if combo_preferred_width:
        lines.append(f"{indent}    comboBoxPreferredWidth: {combo_preferred_width}")
    lines.append(f"{indent}    fact: {fact_ref}")
    lines.append(f"{indent}    indexModel: false")
    if enable_when:
        lines.append(f"{indent}    enabled: {enable_when}")
    lines.append(f"{indent}}}")
    return "\n".join(lines)


def render_textfield(
    fact_ref: str,
    indent: str,
    *,
    label: str = "",
    enable_when: str = "",
    placeholder: str = "",
    label_source: str = "fact.label",
    qml_type: str = "FactTextField",
    extra_lines: list[str] | None = None,
    tr_context: str = "",
) -> str:
    """Render a ``FactTextField`` (or ``LabelledFactTextField``)."""
    if qml_type == "LabelledFactTextField":
        label_line = (
            f"    label: {qml_tr(label, tr_context)}" if label else f"    label: {label_source}"
        )
    else:
        label_line = None

    lines = [f"{indent}{qml_type} {{"]
    if label_line:
        lines.append(f"{indent}{label_line}")
    lines.append(f"{indent}    Layout.fillWidth: true")
    lines.append(f"{indent}    fact: {fact_ref}")
    if enable_when:
        lines.append(f"{indent}    enabled: {enable_when}")
    if placeholder:
        lines.append(f"{indent}    textField.placeholderText: {qml_tr(placeholder, tr_context)}")
    if extra_lines:
        for el in extra_lines:
            lines.append(f"{indent}    {el}")
    lines.append(f"{indent}}}")

    return "\n".join(lines)


def parse_enable_checkbox(data: object) -> EnableCheckboxDef | None:
    """Parse an enableCheckbox dict from JSON into an EnableCheckboxDef."""
    if data is None:
        return None
    data = _require_object(data, "enableCheckbox")
    if not data:
        return None
    return EnableCheckboxDef(
        checked=_string(data, "checked"),
        onClicked=_string(data, "onClicked"),
    )


def parse_button(data: object) -> ButtonDef | None:
    """Parse a button dict from JSON into a ButtonDef."""
    if data is None:
        return None
    data = _require_object(data, "button")
    if not data:
        return None
    return ButtonDef(
        text=_string(data, "text"),
        onClicked=_string(data, "onClicked"),
        enabled=_string(data, "enabled"),
    )
