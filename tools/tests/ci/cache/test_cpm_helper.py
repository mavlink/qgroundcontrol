"""Tests for cpm_helper.py."""

from __future__ import annotations

import json
import sys

import pytest
from ci.cache.cpm_helper import (
    compute_gstreamer_fingerprint,
    linux_gstreamer_fingerprint,
    main,
)
from qgc_tools.configure_inputs import compute_cpm_fingerprint

from ..._helpers import commit_files, git, write_files

pytestmark = pytest.mark.windows


def test_gstreamer_fingerprint_follows_only_what_decides_an_sdk_tree(tmp_path):
    config = tmp_path / ".github/build-config.json"
    config.parent.mkdir()

    def fingerprint(qt: str, sdk: str, plugin: str) -> str:
        gstreamer = {"version": {"sdk": sdk}, "plugins": {"common": [plugin]}}
        config.write_text(json.dumps({"qt": {"version": qt}, "gstreamer": gstreamer}))
        return compute_gstreamer_fingerprint(tmp_path)

    before = fingerprint("6.10", "1.28.4", "coreelements")
    assert fingerprint("6.11", "1.28.4", "playback") == before
    assert fingerprint("6.11", "1.28.5", "playback") != before


def test_linux_gstreamer_fingerprint_tracks_the_meson_build(tmp_path):
    path = tmp_path / ".github/build-config.json"
    path.parent.mkdir()
    (tmp_path / "tools").mkdir()
    lock = tmp_path / "tools/uv.lock"

    def fingerprint(
        *, sdk="1.28", linux="alsa", debug="videotestsrc", apple="applemedia", tool="1"
    ):
        config = {
            "gstreamer": {
                "version": {"sdk": sdk},
                "plugins": {"common": ["rtsp"], "linux": [linux], "apple": [apple]},
            },
            "gstreamer_plugin_policy": {"mock_server_debug": [debug]},
            "tools": {"grype": {"version": tool}},
        }
        path.write_text(json.dumps(config))
        return linux_gstreamer_fingerprint(tmp_path)

    before = fingerprint()
    assert fingerprint(apple="other", tool="2") == before
    assert fingerprint(sdk="1.30") != before
    assert fingerprint(linux="vpx") != before
    assert fingerprint(debug="openh264") != before
    for tool in ("meson", "ninja"):
        lock.write_text(f'[[package]]\nname = "{tool}"\nversion = "2"\n')
        assert fingerprint() != before


def test_prune_drops_only_replaced_versions_of_the_packages_a_build_uses(tmp_path):
    cache, build = tmp_path / "CPM", tmp_path / "build"
    kept = [
        "sdl3/new1/.git/object",
        "sdl3/new1.hash",
        "sdl3/cmake.lock",
        "openssl-src/openssl-3.5.9.tar.gz",
        "unused/old1/source",
        "gstreamer-ios-1.28/tree/lib",
    ]
    replaced = ["sdl3/old1/.git/object", "sdl3/old1.hash", "sdl3/old1.lock"]
    write_files(cache, dict.fromkeys([*kept, *replaced], ""))
    # Git writes its objects read-only, which Windows refuses to delete.
    (cache / replaced[0]).chmod(0o444)
    cmake_cache = {
        "CMakeCache.txt": f"CPM_SOURCE_CACHE:PATH={cache.as_posix()}\n"
        f"CPM_PACKAGE_SDL3_SOURCE_DIR:INTERNAL={cache.as_posix()}/sdl3/new1/sub\n"
        f"CPM_PACKAGE_local_SOURCE_DIR:INTERNAL={tmp_path.as_posix()}/checkout\n"
    }
    write_files(build, cmake_cache)

    assert main(["prune-cache", "--build-dir", str(build)]) == 0

    files = {path.relative_to(cache).as_posix() for path in cache.rglob("*") if path.is_file()}
    assert files == set(kept)
    assert not (cache / "sdl3/old1").exists()


def test_prune_without_a_configured_build_deletes_nothing(tmp_path, monkeypatch):
    monkeypatch.chdir(tmp_path)
    write_files(tmp_path, {"sdl3/old1/source": ""})
    assert main(["prune-cache", "--build-dir", "missing"]) == 1
    assert (tmp_path / "sdl3/old1/source").exists()


def _seed(tmp_path):
    import json

    root = tmp_path / "repo"
    root.mkdir()
    (root / "CMakeLists.txt").write_text("project(test)\n")
    seed = tmp_path / "seed"
    (seed / "sources/package").mkdir(parents=True)
    (seed / "sources/package/file").write_text("cached source")
    (seed / "manifest.json").write_text(
        json.dumps(
            {
                "schema": 1,
                "fingerprint": compute_cpm_fingerprint(root),
                "bytes": 13,
                "prepare_seconds": 30,
            }
        )
    )
    return root, seed


def test_seed_copies_into_writable_cache_without_modifying_image(tmp_path):
    from ci.cache.cpm_helper import seed_cache

    root, seed = _seed(tmp_path)
    original = seed / "sources/package/file"
    original.chmod(0o444)
    destination = tmp_path / "workspace/.cache/CPM"
    assert seed_cache(root, destination, seed)
    copy = destination / "package/file"
    assert copy.stat().st_mode & 0o200
    copy.write_text("updated dependency")
    assert original.read_text() == "cached source"
    assert not seed_cache(root, destination, seed)
    assert copy.read_text() == "updated dependency"


def test_changed_dependencies_skip_seed(tmp_path):
    from ci.cache.cpm_helper import seed_cache

    root, seed = _seed(tmp_path)
    (root / "CMakeLists.txt").write_text("project(changed)\n")
    destination = tmp_path / "cache"
    assert not seed_cache(root, destination, seed)
    assert not destination.exists()


def test_interrupted_seed_copy_leaves_no_partial_cache(tmp_path, monkeypatch):
    import pytest
    from ci.cache import cpm_helper

    root, seed = _seed(tmp_path)
    destination = tmp_path / "cache"

    def fail(source, target, **kwargs):
        target.mkdir()
        (target / "partial").write_text("partial")
        raise OSError("disk full")

    monkeypatch.setattr(cpm_helper.shutil, "copytree", fail)
    with pytest.raises(OSError, match="disk full"):
        cpm_helper.seed_cache(root, destination, seed)
    assert not destination.exists()
    assert not list(tmp_path.glob(".qgc-cpm-copy-*"))


@pytest.mark.skipif(sys.platform == "win32", reason="runner images build CPM seeds on Linux")
@pytest.mark.usefixtures("isolated_git")
def test_seed_creation_with_real_cmake_configuration(tmp_path):
    import json
    import shutil
    from pathlib import Path

    from ci.cache.cpm_helper import create_seed

    root = tmp_path / "repo"
    root.mkdir()
    git(root, "init", "-q")
    presets = {"version": 6, "configurePresets": [{"name": "Linux", "generator": "Ninja"}]}
    files = {
        "CMakeLists.txt": 'cmake_minimum_required(VERSION 3.25)\nproject(Seed NONE)\nfile(MAKE_DIRECTORY "$ENV{CPM_SOURCE_CACHE}/package")\nfile(WRITE "$ENV{CPM_SOURCE_CACHE}/package/source" "downloaded source")\n',
        "CMakePresets.json": json.dumps(presets),
    }
    commit_files(root, files, "fixture")
    qt = tmp_path / "qt"
    (qt / "bin").mkdir(parents=True)
    cmake = shutil.which("cmake")
    assert cmake
    (qt / "bin/qt-cmake").symlink_to(Path(cmake).resolve())
    seed = tmp_path / "seed"
    create_seed(root, qt, seed)
    manifest = json.loads((seed / "manifest.json").read_text())
    assert manifest["fingerprint"] == compute_cpm_fingerprint(root)
    assert len(manifest["source_commit"]) == 40
    assert manifest["bytes"] == len("downloaded source")
