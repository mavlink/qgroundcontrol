"""Check effective definitions after CMake has propagated usage requirements."""

import json
import re
import sys
from pathlib import Path

database, config, application, *groups = sys.argv[1:]
tests = {"QGCUnitTests", *groups}
link_libraries = {"QGCComms", "QGCLinkManager", "QGCGPS", "QGCVehicle"}
consumers = tests | {application, "QGCCore", "QGCAppStartup"} | link_libraries
consumers.update(f"{target}Consumer" for target in link_libraries)
private_link_libraries = {
    "QGCComponentInformation",
    "QGCVehicleCommands",
    "QGCVehicleFTP",
    "QGCVehicleParameters",
}
mocklink_targets = (
    consumers
    | private_link_libraries
    | {f"{target}_verify_interface_header_sets" for target in link_libraries}
)
mocklink_resources = tuple(
    f"{target}_resources_" for target in link_libraries | private_link_libraries | {"QGCCore"}
)
sources = (Path(__file__).parents[2] / "src").as_posix() + "/"
qt_definitions = {"QT_DISABLE_DEPRECATED_UP_TO", "QT_ENABLE_STRICT_MODE_UP_TO"}
if config == "Release":
    qt_definitions.add("QT_MESSAGELOGCONTEXT")
seen = set()

for entry in json.loads(Path(database).read_text(encoding="utf-8")):
    command = entry["command"]
    # Older CMake versions only give the object path in the command.
    output = entry.get("output", command).replace("\\", "/")
    match = re.search(r"CMakeFiles/([^/]+)\.dir/", output)
    if not match:
        continue
    target = match[1]
    seen.add(target)
    flags = set(
        re.findall(
            r"[-/]D(QGC_UNITTEST_BUILD|QGC_ENABLE_MOCKLINK|QT_QML_NO_CACHEGEN|QGC_FFMPEG_VIDEO|QGC_FFMPEG_LIB[A-Z]+_MAJOR)\b",
            command,
        )
    )
    expected = set()
    if target in tests or "QGC_PORTABLE_TEST" in command:
        expected.add("QGC_UNITTEST_BUILD")
    if target in mocklink_targets or target.startswith(mocklink_resources):
        expected.add("QGC_ENABLE_MOCKLINK")
    if target == "QGCFFmpegVideo":
        expected.update(f"QGC_FFMPEG_LIB{lib}_MAJOR" for lib in ("AVCODEC", "AVFORMAT", "AVUTIL"))
    if "QGCFFmpegTests" in tests and Path(entry["file"]).name in {
        "VideoBackend.cc",
        "VideoReceiverContractTest.cc",
    }:
        expected.add("QGC_FFMPEG_VIDEO")
    if flags != expected:
        sys.exit(f"{target} ({entry['file']}) has {sorted(flags)}, expected {sorted(expected)}")
    # Only project targets have unity units.
    if entry["file"].replace("\\", "/").startswith(sources) or "/Unity/" in output:
        missing_qt = qt_definitions - set(re.findall(r"[-/]D(QT_[A-Z_]+)", command))
        if missing_qt:
            sys.exit(f"{target} ({entry['file']}) lacks {sorted(missing_qt)}")

if missing := consumers - seen:
    sys.exit(f"No compile commands for {sorted(missing)}")
