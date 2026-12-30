# Settings QML Generator

Generates the application settings pages from JSON:

- `src/AppSettings/pages/SettingsPages.json`: the ordered page list
- `src/AppSettings/pages/<Page>.SettingsUI.json`: the layout of each page
- `src/Settings/*.SettingsGroup.json`: fact metadata, used to validate settings and pick controls

CMake runs the generator at configure and build time and writes the pages to the build tree. New
pages need no CMake change. To inspect the output, run it from the repository root (needs Jinja2):

```bash
python3 -m tools.generators.settings_qml.generate_pages \
    --output-dir build/generated-settings-qml
```

Unknown keys in the page list, pages, groups and controls fail the build; these also accept a
`comment` key.
`label`, `heading`, `sectionName`, `keywords`, `placeholder` and page `name` are plain text and must
not contain `"`, `\` or newlines. Values called "expression" below are emitted as raw QML.

## `SettingsPages.json`

The ordered list of pages in the Settings sidebar.

```json
{
    "version": 1,
    "fileType": "SettingsPages",
    "pages": [
        {
            "name": "General",
            "qml": "GeneralSettings.qml",
            "icon": "qrc:/res/QGCLogoWhite.svg",
            "pageDefinition": "General.SettingsUI.json"
        },
        { "heading": "Connections" },
        {
            "name": "Comm Links",
            "qml": "CommLinksSettings.qml",
            "icon": "qrc:/InstrumentValueIcons/usb.svg",
            "url": "qrc:/path/to/HandWritten.qml"
        }
    ]
}
```

| Page key | Description |
| --- | --- |
| `name` | Sidebar display name (required) |
| `icon` | `qrc:` path of the sidebar icon (required) |
| `qml` | Output file name, e.g. `GeneralSettings.qml`. Bare name, unique ignoring case, not `SettingsPagesModel.qml` |
| `pageDefinition` | `*.SettingsUI.json` file to generate from (bare name; requires `qml`) |
| `url` | `qrc:` URL of a hand-written page; use instead of `pageDefinition` |
| `visible` | Expression; the entry is hidden when falsy |

Two other entries start a new group of pages, and hide when no page in it is available:

| Entry | Description |
| --- | --- |
| `{ "heading": "Logs" }` | A heading (translatable) |
| `{ "divider": true }` | A divider without a heading |

## Custom build overlay

In a custom build, CMake passes `--custom-pages-dir` and `--custom-settings-dir` when
`<custom>/src/AppSettings/pages` and `<custom>/src/Settings` exist:

- `<custom pages>/SettingsPages.json` is merged into the stock list. An entry whose `name` matches
  an existing page replaces it in place; other entries, headings and dividers included, are appended unless positioned.
  Appended pages join the last group, "Developer", so position a page or append a `heading` before it:

  | Overlay key | Description |
  | --- | --- |
  | `insertAfter` | Insert after the named page |
  | `insertBefore` | Insert before the named page |
  | `remove` | Remove the named page (no other keys except `comment`) |

  `insertAfter` and `insertBefore` are exclusive, and neither is allowed on a replacement.
- A `*.SettingsUI.json` in the custom pages directory shadows a stock file of the same name.
- `*.SettingsGroup.json` files in the custom settings directory describe groups registered at
  runtime with `SettingsManager::registerCustomSettingsGroup`. The accessor is the camelCased file
  stem plus `Settings` (`Custom.SettingsGroup.json` → `customSettings`) and must not collide with a
  stock accessor.

See `custom-example` for a working reference.

## `*.SettingsUI.json`

The layout of one settings page.

| Key | Description |
| --- | --- |
| `fileType` | `"SettingsUI"` |
| `version` | `1` |
| `bindings` | Object of name → expression, declared as page properties |
| `imports` | Extra QML modules to import, e.g. `QGroundControl.GPS` |
| `groups` | Array of groups |

`bindings` is the usual way to alias a long accessor:

```json
"bindings": {
    "_appSettings": "QGroundControl.settingsManager.appSettings"
}
```

### `group`

A group box with an optional heading. It is also hidden when none of its settings is user-visible.

| Key | Description |
| --- | --- |
| `heading` | Group heading (translatable) |
| `headingDescription` | Expression for a description under the heading |
| `showWhen` | Expression; group hidden when falsy |
| `enableWhen` | Expression; group disabled when falsy (not applied to `component` groups) |
| `sectionName` | Name for search and for links from other views; defaults to `heading` |
| `keywords` | Extra search terms (array, or comma-separated string) |
| `controls` | Array of controls |
| `component` | Hand-written QML component to use as the whole group, instead of `controls` |
| `properties` | Bindings set on `component` (component groups only; see [`properties`](#properties)) |
| `missing` | Strings describing UI not yet generated; each shows as an italic `TODO:` label |

### `control`

| Key | Applies to | Description |
| --- | --- | --- |
| `setting` | all but `component`, `info` (required) | `"<accessor>.<factName>"`, e.g. `appSettings.qLocaleLanguage`. The accessor is the `SettingsManager` property; unknown settings fail the build |
| `control` | all | Control type; auto-detected when omitted |
| `label` | all | Label; defaults to `fact.label` |
| `showWhen` | all | Visibility expression (fact controls also require the fact's `userVisible`) |
| `enableWhen` | all | `enabled` expression |
| `placeholder` | `textfield` | Placeholder text |
| `value` | `info` | Expression for the displayed text |
| `component` | `component` | Hand-written QML component name |
| `properties` | `browse`, `scaler`, `component` | Extra [property bindings](#properties) |
| `enableCheckbox` | `slider` | See [`slider` and `info` objects](#slider-and-info-objects) |
| `button` | `slider`, `info` | See [`slider` and `info` objects](#slider-and-info-objects) |

### Control types

Without `control`, the fact's metadata decides: `bool` gives `checkbox`, `enumStrings` gives
`combobox`, anything else `textfield`. Settings declared only in C++
(`DECLARE_SETTINGSFACT_NO_FUNC`) have no metadata and need an explicit `control` other than
`textfield`. Fact controls show the fact's `shortDescription` underneath, unless it repeats the
label.

| `control` | Widget |
| --- | --- |
| `checkbox` | `FactCheckBoxSlider` |
| `combobox` | `LabelledFactComboBox` |
| `textfield` | `LabelledFactTextField` |
| `slider` | Slider with optional enable checkbox and button |
| `browse` | `LabelledFactBrowse` file or folder picker. On mobile it needs the `folder` property and picks files only (pair a folder with `showWhen: "!ScreenTools.isMobile"`) |
| `scaler` | `LabelledFactIncrementer` percentage scaler (for `uiScalePercent`) |
| `component` | The hand-written component named by `component` |
| `info` | Read-only `LabelledLabel` showing `label` and `value`, with an optional `button` |

### `slider` and `info` objects

| Key | Shape |
| --- | --- |
| `enableCheckbox` | `{ "checked": "expr", "onClicked": "body" }` |
| `button` | `{ "text": "label", "onClicked": "body", "enabled": "expr" }` (ignored without `text`) |

### `properties`

Maps QML property names to values. Booleans and numbers become QML literals; strings are emitted as
expressions. Controls cannot set `id`, `objectName`, `label`, `fact` or `enabled`; groups cannot set
`id`.

```json
{
    "setting": "flyViewSettings.osmFilePath",
    "control": "browse",
    "properties": {
        "selectFolder": false,
        "folder": "QGroundControl.settingsManager.appSettings.missionSavePath",
        "nameFilters": "[ qsTr(\"OpenStreetMap files (*.osm)\") ]"
    }
}
```

### objectName conventions (UI test hooks)

QML UI tests (`test/QmlUITests/`) find items with `QmlUITestBase::findVisibleItem`:

| Item | objectName |
| --- | --- |
| Page root | `settingsPage_<PageName>` |
| Headed group | `settingsGroup_<Heading>` |
| Text field | `settingsTextField_<factName>` |
| Checkbox | `settingsCheckBox_<factName>` |

Names and headings are stripped to `[A-Za-z0-9_]` (`settingsPage_RemoteID`). Generation fails if a
heading strips to nothing or two headings on a page give the same objectName. The page's flickable
is `settingsPageFlickable`, for `QmlUITestBase::scrollIntoView`. See
`test/QmlUITests/RemoteIDSettingsUITest.cc`.

## Complete example

```json
{
    "version": 1,
    "fileType": "SettingsUI",
    "bindings": {
        "_appSettings": "QGroundControl.settingsManager.appSettings"
    },
    "groups": [
        {
            "heading": "General",
            "keywords": ["language", "locale", "theme", "color scheme"],
            "controls": [
                { "setting": "appSettings.qLocaleLanguage", "control": "combobox" },
                { "setting": "appSettings.indoorPalette" },
                {
                    "setting": "appSettings.audioVolume",
                    "control": "slider",
                    "enableCheckbox": {
                        "checked": "!_appSettings.audioMuted.rawValue",
                        "onClicked": "{ _appSettings.audioMuted.rawValue = !enableCheckBoxChecked }"
                    },
                    "button": {
                        "text": "Test",
                        "onClicked": "QGroundControl.testAudioOutput()",
                        "enabled": "!_appSettings.audioMuted.rawValue"
                    }
                }
            ]
        },
        {
            "heading": "Advanced",
            "component": "MyHandWrittenAdvancedGroup"
        }
    ]
}
```
