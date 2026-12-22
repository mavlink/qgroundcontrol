# Vehicle Config QML Generator

Generates vehicle setup pages from JSON. Each `<Name>.VehicleConfig.json` becomes
`<Name>Component.qml` in the build tree. CMake does this for
`src/AutoPilotPlugins/APM/VehicleConfig/`. Wiring up a new page is described in
[Generated Vehicle Config Pages](../../../docs/en/qgc-dev-guide/views/vehicle_config_generation.md).

## Quick start

From the repository root (needs Jinja2):

```bash
python3 tools/generators/config_qml/generate_pages.py \
    --pages-dir src/AutoPilotPlugins/APM/VehicleConfig \
    --output-dir build/generated-config-qml
```

`tools/tests/generators/test_config_qml_snapshots.py` pins the QML generated from every
`src/AutoPilotPlugins/*/VehicleConfig/*.VehicleConfig.json`. After an intended page or generator
change, refresh it and review the `.ambr` diff:

```bash
uv run --frozen --project tools --group test pytest -q tools/tests/generators/test_config_qml_snapshots.py --snapshot-update
```

## JSON schema

Unknown keys at the top level and in `params`, sections, controls, `repeat` and `disabledSection`
fail the build; these also accept `comment`. Titles, labels,
keywords and headings must not contain `"`, `\` or newlines. Values called "expression" are emitted
as raw QML.

### Top-level object

| Key | Description |
| --- | --- |
| `fileType` | `"VehicleConfig"` |
| `version` | `1` |
| `constants` | Object of name → literal, emitted as read-only properties |
| `params` | Object of name → [parameter declaration](#params) |
| `bindings` | Object of name → expression, emitted as properties |
| `imports` | Extra QML modules to `import` |
| `controllerType` | Controller QML type; default `FactPanelController` |
| `sections` | Array of [sections](#section), rendered top to bottom |

### `params`

Each key becomes a property. The value is a parameter name, or an object:

```json
"params": {
    "rateParam": "LOG_FILE_RATEMAX",
    "backendParam": { "name": "LOG_BACKEND_TYPE", "required": true }
}
```

| Key | Default | Description |
| --- | --- | --- |
| `name` | (required) | MAVLink parameter name |
| `required` | `false` | `true` reports the parameter as missing if absent; `false` silently gives null |
| `existsOnly` | `false` | `true` gives a boolean (does the parameter exist) instead of a fact |

Parameter names (here, in `param`, `linkedParams` keys, and repeat `paramPrefix`, `probePostfix` and
`enableParam`) must match `[A-Za-z0-9_]+`, optionally prefixed with `noremap.`.

### `section`

| Key | Description |
| --- | --- |
| `title` | Section heading (translatable). It is also the section ID that `VehicleComponent` reads from this file |
| `image` | `qrc:` path of a section icon |
| `showWhen` | Expression; section hidden when falsy |
| `keywords` | Array of extra search terms |
| `controls` | Array of [controls](#control) |
| `component` | Hand-written QML component to use instead of `controls`; it receives `controller` |
| `repeat` | [Repeat](#repeat) the section per indexed parameter instance |

### `control`

| Key | Description |
| --- | --- |
| `param` | MAVLink parameter name |
| `setting` | Settings fact instead of `param`, e.g. `flyViewSettings.showAltimeter` |
| `control` | [Control type](#control-types); default `textfield` |
| `label` | Label; defaults to the fact's `shortDescription` |
| `optional` | The parameter may not exist; the control is then hidden. Already the case for every `param` unless `params` declares it `required: true` |
| `showWhen` | Visibility expression, applied on top of the existence check |
| `enableWhen` | `enabled` expression |
| `indent` | `true` indents the control |

The other control keys belong to one type and are listed below.

### Control types

The type is never auto-detected from parameter metadata. An unrecognized type, or a type whose
required object is missing, silently becomes a text field.

| `control` | Widget | Type-specific keys |
| --- | --- | --- |
| `textfield` (default) | `LabelledFactTextField` | `description` (help text below) |
| `combobox` | `LabelledFactComboBox` | `enumValues` |
| `checkbox` | `FactCheckBoxSlider` | |
| `toggleCheckbox` | `QGCCheckBoxSlider` with custom logic | `toggleCheckbox` |
| `slider` | Slider with optional enable checkbox and button | `sliderMin`, `sliderMax`, `enableCheckbox`, `button` |
| `factslider` | `FactSlider` in a group box | `sliderFrom`, `sliderTo`, `majorTickStepSize`, `decimalPlaces`, `description` (help text above), `linkedParams` |
| `radiogroup` | Label and radio buttons | `options`, `raw` |
| `bitmask` | `FactBitmask` (ignores `label`, which is still searchable) | `firstEntryIsAll` |
| `bitmaskCheckbox` | `FactBitMaskCheckBoxSlider` | `bitMask` |
| `dialogButton` | Button opening a popup dialog; with `param`, beside a text field | `dialogButton` |
| `actionButton` | Button calling a method | `actionButton` |
| `label` | Static text from `label` | `warning`, `smallFont` |
| `component` | Hand-written component, given `controller`; only `showWhen` and `indent` apply | `component` |

| Key | Value |
| --- | --- |
| `enumValues` | `[ { "value": 0, "label": "Disabled" } ]`, for parameters without enum metadata; `value` is a number or string |
| `sliderMin`, `sliderMax`, `sliderFrom`, `sliderTo` | Number; overrides the range |
| `majorTickStepSize` | Number; defaults to the fact's increment |
| `decimalPlaces` | Number |
| `linkedParams` | `{ "PARAM_NAME": "expression" }`, written when the slider changes; `value` is the slider value |
| `enableCheckbox`, `button` | Same shapes as [in settings pages](../settings_qml/README.md#slider-and-info-objects) |
| `options` | `[ { "label": "RTL", "value": "expr", "checked": "expr" } ]`; `value` is what a click writes |
| `raw` | `true` writes `rawValue` instead of `value` |
| `firstEntryIsAll` | `true` makes the first checkbox all/none |
| `bitMask` | The bit this checkbox controls |
| `toggleCheckbox` | `{ "checked": "expr", "onChecked": "body", "onUnchecked": "body" }` |
| `dialogButton` | `{ "text": "label", "dialogComponent": "Type", "dialogParams": { "name": "expr" }, "buttonAfter": true }`; `buttonAfter: false` puts the button before the text field |
| `actionButton` | `{ "text": "label", "onClicked": "body" }` |
| `warning`, `smallFont` | `true` for warning color or small text |

### `repeat`

Repeats a section per instance (`BAT1_…`, `BAT2_…`). Inside it, `param` is a suffix such as
`_SOURCE`, and expressions can build the full name with `_fullParamName()`. The section `title` must
not contain `{index}`.

| Key | Description |
| --- | --- |
| `paramPrefix` | e.g. `"BAT"` |
| `probePostfix` | Suffix probed to count instances, e.g. `"_SOURCE"` |
| `startIndex` | First index; default `1` |
| `firstIndexOmitsNumber` | `true` names the first instance `BAT`, not `BAT1` |
| `indexing` | `"apm_battery"` for `BATT_`, `BATT2_` … `BATT9_`, `BATTA_` … (ignores the two keys above) |
| `enableParam` | Hide instances whose value equals `disabledParamValue` |
| `disabledParamValue` | The "disabled" value, usually a binding or constant name; required with `enableParam` |
| `disabledSection` | With `enableParam`, a section listing disabled instances: `heading`, and optional `enabledParamValue` (a checkbox writes it; without it a combobox is shown) |

## Complete example

```json
{
    "fileType": "VehicleConfig",
    "version": 1,
    "sections": [
        {
            "title": "Storage",
            "keywords": ["logging", "log", "sd card"],
            "controls": [
                { "param": "LOG_BACKEND_TYPE", "control": "bitmask" },
                { "param": "LOG_MAX_FILES", "label": "Maximum retained log files" }
            ]
        },
        {
            "title": "Options",
            "controls": [
                {
                    "param": "EK3_LOG_LEVEL",
                    "label": "EKF3 logging verbosity",
                    "control": "combobox",
                    "enumValues": [
                        { "value": 0, "label": "Full logging" },
                        { "value": 3, "label": "Disabled" }
                    ]
                }
            ]
        }
    ]
}
```
