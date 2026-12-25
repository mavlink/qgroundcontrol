"""Changes to the custom-plugin overlay build Linux, whose custom-plugin job is its only build."""

import json

from ci.planning.detect_changes import build_patterns

from ..._helpers import REPO_ROOT, get_steps, load_workflow
from .._workflows import local_action


def test_custom_example_changes_build_linux():
    steps = get_steps(load_workflow("linux.yml"), "custom-plugin")
    (configure,) = (step for step in steps if local_action(step) == "cmake-configure")
    presets = json.loads((REPO_ROOT / "cmake/presets/Linux.json").read_text(encoding="utf-8"))
    (preset,) = (
        entry
        for entry in presets["configurePresets"]
        if entry["name"] == configure["with"]["preset"]
    )
    assert preset["cacheVariables"]["QGC_CUSTOM_DIR"] == "custom-example"
    assert any(
        pattern.search("custom-example/src/CustomPlugin.cc") for pattern in build_patterns("linux")
    )
