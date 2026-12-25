# QGroundControl string translations

QGC uses Qt Linguist, with translations crowd-sourced on
[Crowdin](https://crowdin.com/project/qgroundcontrol). Add a new language in the Crowdin settings.

Crowdin's GitHub integration ([`crowdin.yml`](../../crowdin.yml)) syncs `qgc.ts` and `qgc-json.ts` daily and
opens a pull request with new translations.

## Updating source files

The `lupdate.yml` workflow regenerates the `.ts` source files every Sunday (or on manual dispatch) and opens a
pull request. Locally:

```bash
just translations           # qgc_lupdate.py: lupdate, JSON extraction, pseudo-localized `eo` catalogs
just translations --check   # Only report bad tr() calls; leaves translation files untouched
```

`lupdate` comes from `QT_ROOT_DIR`, a standard Qt install, or `PATH`. The script fails on a `tr()` call that
`lupdate` rejects or cannot extract, which would break every later weekly update, so Linux CI runs `--check` on
pull requests.

## C++ and QML strings

Use `tr()` (C++) and `qsTr()` (QML). These `tr()` forms fail:

- In a class with neither `Q_OBJECT` nor `Q_DECLARE_TR_FUNCTIONS(ClassName)`.
- Outside a class; use `QCoreApplication::translate("ClassName", "...")`.
- Through an object (`object->tr()`); use `ClassName::tr("...")`.

## JSON strings

[`qgc_lupdate_json.py`](qgc_lupdate_json.py) extracts translatable strings from the JSON metadata files under
`src/`.

> **Important:** JSON filenames must be unique, because the filename is the translation context. The filename
> must also match the file's Qt resource alias, because QGC reads it by alias.

Set a root `fileType` of `MAVCmdInfo` or `FactMetaData` to use these defaults:

| `fileType` | `translateKeys` | `arrayIDKeys` |
| --- | --- | --- |
| `MAVCmdInfo` | `label,enumStrings,friendlyName,description` | `rawName,comment` |
| `FactMetaData` | `shortDescription,longDescription,enumStrings` | `name` |

Otherwise set the root keys yourself: `translateKeys` (comma-separated keys to translate) and `arrayIDKeys`
(per-element keys that identify an array entry, to give the translator context).

To translate equal strings in one file differently, add a note to the translator before the string:

```json
"foo": "#loc.disambiguation#This is the foo version of baz#baz"
```

## Placeholder check

`check_placeholders.py` fails when a new or changed translation doesn't keep the source's set of placeholders
(`%1`-`%99`, `%L1`-`%L99`, `%n`, `%Ln`) or has a malformed one (`% 1`, `%0`, `%100`). Reordering and repeating
are allowed. Unchanged defects are ignored, as are vanished, obsolete, and empty translations; nonempty
unfinished ones are checked because `lrelease` ships them. It runs as the `qt-translation-placeholders`
pre-commit hook, including on Crowdin pull requests.

```bash
uv run --directory tools --group scripts python -m translations.check_placeholders --base-ref HEAD
uv run --directory tools --group scripts python -m translations.check_placeholders \
    --base-ref origin/master translations/qgc_source_ko_KR.ts
```

Catalog paths are repository-relative. `--base-ref` is the exact baseline, not a merge base; it defaults to
`PRE_COMMIT_FROM_REF`, else `HEAD`, and `EMPTY` checks every message.
