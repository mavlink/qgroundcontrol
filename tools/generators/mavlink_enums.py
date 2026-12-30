#!/usr/bin/env python3
"""Extract enum definitions from MAVLink dialect headers and emit:

  1. MAVLinkEnums.h       — C-compatible enum typedefs and optional command names
  2. MAVLinkEnumsQml.h    — Q_NAMESPACE + Q_ENUM_NS wrapper for QML exposure
  3. MAVLinkEnumsQml.cc   — anchor TU so AUTOMOC generates the meta-object

Usage: mavlink_enums.py <mavlink_include_dir> <enums_h_output> [<qml_h_output> <qml_cc_output>]

If the QML paths are omitted they are derived from <enums_h_output>'s directory.
"""

import re
import sys
from pathlib import Path
from textwrap import indent

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import _bootstrap as _bootstrap
from common.io import write_text_if_changed

ENUM_DECL_RE = re.compile(r"^\s*typedef\s+enum\s+([A-Z_][A-Z0-9_]*)\b", re.MULTILINE)
# mavgen's opt-in diagnostic macros on enum entries and typedef names; mavlink's protocol.h,
# which the generated headers do not include, defines them.
ENUM_DIAGNOSTIC_MACRO_RE = re.compile(r"(?:[ \t]+MAVLINK_ENUM_[A-Z_]+)+(?=[ \t]*[=;])")


def extract_enum_block(dialect_header_path):
    try:
        with open(dialect_header_path) as f:
            lines = f.readlines()
    except FileNotFoundError:
        return ""

    in_enums = False
    out = []
    for line in lines:
        if "// ENUM DEFINITIONS" in line:
            in_enums = True
            continue
        if "// MESSAGE DEFINITIONS" in line:
            break
        if in_enums:
            out.append(line)
    return ENUM_DIAGNOSTIC_MACRO_RE.sub("", "".join(out))


def find_dialects(mavlink_dir):
    dialects = []
    mavlink_dir = Path(mavlink_dir)
    for dialect_dir in sorted(mavlink_dir.iterdir()):
        entry = dialect_dir.name
        dialect_header = dialect_dir / f"{entry}.h"
        if dialect_dir.is_dir() and dialect_header.is_file():
            dialects.append((entry, dialect_header))
    return dialects


def strip_duplicate_blocks(enums_text, enum_bodies, dialect):
    """Drop duplicate `typedef enum X { ... } X;` blocks (warn on each); record kept bodies in enum_bodies."""
    out = []
    i = 0
    while True:
        m = ENUM_DECL_RE.search(enums_text, i)
        if not m:
            out.append(enums_text[i:])
            break
        out.append(enums_text[i : m.start()])

        name = m.group(1)
        closer = re.compile(r"\}\s*" + re.escape(name) + r"\s*;", re.MULTILINE)
        c = closer.search(enums_text, m.start())
        if not c:
            sys.exit(
                f"mavlink_enums.py: enum '{name}' in dialect '{dialect}' has no closing '}} {name};'"
            )
        block_end = c.end()

        if name in enum_bodies:
            sys.stderr.write(
                f"mavlink_enums.py: duplicate enum '{name}' in dialect '{dialect}' — "
                "keeping first occurrence\n"
            )
        else:
            body = enums_text[m.end() : c.start() + 1].lstrip()
            enum_bodies[name] = body
            out.append(enums_text[m.start() : m.end()])
            if base := enum_base(body, qml=False):
                # Keep the dialect's C syntax outside MSVC C++.
                out.append(f"\n#if defined(_MSC_VER) && defined(__cplusplus)\n{base}\n#endif\n")
            out.append(enums_text[m.end() : block_end])
        i = block_end
    return "".join(out)


def build_enums_header(dialects):
    parts = [
        """\
#pragma once

/// @file MAVLinkEnums.h
/// @brief MAVLink enums and optional command names - no message pack/unpack code.
///
/// AUTO-GENERATED from MAVLink dialect headers during the build.
/// Do not edit manually. Regenerate via tools/generators/mavlink_enums.py.

#ifdef __cplusplus
extern "C" {
#endif
"""
    ]
    enum_bodies = {}
    for name, path in dialects:
        enums = extract_enum_block(path)
        if not enums.strip():
            continue
        filtered = strip_duplicate_blocks(enums, enum_bodies, name)
        if filtered.strip():
            parts.append(f"\n// ---- enums from {name}/{name}.h ----\n")
            parts.append(filtered)
    if "MAV_CMD" in enum_bodies:
        body = _without_comments(enum_bodies["MAV_CMD"])
        parts.append("\n#ifdef MAVLINK_USE_MESSAGE_INFO\n")
        parts.append(
            "static inline const char* qgc_mavlink_command_name(unsigned int command)\n{\n"
        )
        for name in re.findall(r"\b(MAV_CMD_[A-Z0-9_]+)\s*=", body):
            if name != "MAV_CMD_ENUM_END":
                parts.append(f'    if (command == {name}) {{ return "{name}"; }}\n')
        parts.append("    return 0;\n}\n#endif\n")
    parts.append("""
#ifdef __cplusplus
}
#endif
""")
    return "".join(parts), enum_bodies


def _without_comments(body):
    return re.sub(r"/\*.*?\*/|//[^\n]*", "", body, flags=re.DOTALL)


def enum_base(body, *, qml):
    # mavgen emits literal values. MSVC otherwise truncates enums wider than 32 bits.
    body = _without_comments(body)
    values = [
        int(value, 0)
        for value in re.findall(r"=\s*(-?(?:0[xX][0-9a-fA-F]+|[0-9]+))\s*(?:,|}|$)", body)
    ]
    signed = any(value < 0 for value in values)
    limit = 1 << (31 if signed else 32)
    if all(-(1 << 31) <= value < limit for value in values):
        return ""
    if qml:
        return " : qint64" if signed else " : quint64"
    return " : long long" if signed else " : unsigned long long"


def build_qml_header(enum_bodies):
    # moc ignores `using ::NAME;`, so the enums must be declared inside the namespace.
    enum_lines = "\n\n".join(
        indent(f"enum {name}{enum_base(body, qml=True)}\n{body};\nQ_ENUM_NS({name})", "    ")
        for name, body in enum_bodies.items()
    )
    return f"""\
#pragma once

/// @file MAVLinkEnumsQml.h
/// @brief Q_NAMESPACE wrapper exposing every MAVLink enum to QML and Qt meta-object.
///
/// AUTO-GENERATED. Do not edit manually.

#include <QtCore/QObject>
#include <QtCore/QtTypes>
#include <QtQmlIntegration/qqmlintegration.h>

#include "MAVLinkEnums.h"

namespace MAVLinkEnums {{
    Q_NAMESPACE
    QML_NAMED_ELEMENT(MAVLinkEnums)

{enum_lines}
}}
"""


def build_qml_anchor_cc():
    return """\
/// AUTO-GENERATED. Anchor translation unit so AUTOMOC generates the
/// meta-object for the MAVLinkEnums namespace.
#include "MAVLinkEnumsQml.h"
"""


def main():
    if len(sys.argv) not in (3, 5):
        print(
            f"Usage: {sys.argv[0]} <mavlink_include_dir> <enums_h_output> "
            "[<qml_h_output> <qml_cc_output>]",
            file=sys.stderr,
        )
        sys.exit(1)

    mavlink_dir = Path(sys.argv[1])
    enums_h_path = Path(sys.argv[2])

    if not mavlink_dir.is_dir():
        print(f"Error: {mavlink_dir} is not a directory", file=sys.stderr)
        sys.exit(1)

    dialects = find_dialects(mavlink_dir)
    if not dialects:
        print(f"Error: no dialect headers found in {mavlink_dir}", file=sys.stderr)
        sys.exit(1)

    enums_h, enum_bodies = build_enums_header(dialects)
    if len(sys.argv) == 5:
        qml_h_path = Path(sys.argv[3])
        qml_cc_path = Path(sys.argv[4])
    else:
        out_dir = enums_h_path.resolve().parent
        qml_h_path = out_dir / "MAVLinkEnumsQml.h"
        qml_cc_path = out_dir / "MAVLinkEnumsQml.cc"

    written: list[Path] = []
    if write_text_if_changed(enums_h_path, enums_h):
        written.append(enums_h_path)
    if write_text_if_changed(qml_h_path, build_qml_header(enum_bodies)):
        written.append(qml_h_path)
    if write_text_if_changed(qml_cc_path, build_qml_anchor_cc()):
        written.append(qml_cc_path)

    if written:
        print(
            f"Generated {len(enum_bodies)} enums from {len(dialects)} dialects -> {', '.join(p.name for p in written)}"
        )
    else:
        print("MAVLinkEnums.h / MAVLinkEnumsQml.{h,cc} up to date")


if __name__ == "__main__":
    main()
