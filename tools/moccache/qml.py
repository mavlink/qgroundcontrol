"""Caches qmlcachegen, Qt's QML compiler, next to the moc entries.

qmlcachegen can't report which files it read, so the key covers all it may read: every type
description and qmldir, Qt's own QML files, and each project file that the input names, directly or
through another one. Once those files exist, the build digests them into an index (--index-qml), which
every run (--qmlcachegen) looks its input up in.

A run is cached only if all its arguments are understood and it prints nothing.
"""

from __future__ import annotations

import collections
import contextlib
import hashlib
import os
import posixpath
import re
import sys
import zlib
from dataclasses import dataclass
from pathlib import Path
from typing import TYPE_CHECKING

from .core import (
    _BASEDIR_TOKEN,
    _atomic_write,
    _basedir_pattern,
    _basedir_prefixes,
    _cache_dir,
    _describe_args_change,
    _index_add,
    _index_path,
    _index_read,
    _log_stat,
    _moc_identity,
    _normalize_basedir,
    _read_key_parts,
    _sha256_file,
    _sha256_file_normalized,
)

if TYPE_CHECKING:
    from collections.abc import Iterator

_SCRIPTS = (".qml", ".js", ".mjs")
_WORD = re.compile(r"\w+")
# Where a C++ type is declared never changes the generated code, but moves with every line added above it.
_LINE_NUMBERS = re.compile(rb"\blineNumber(?:InResolvedFile)?: \d+")

_OUTPUTS = "outputs"
# The leading parts of a key, by the reason for a miss when they differ
_KEY_PARTS = (
    "miss-qml-compiler-changed",
    "miss-qml-types-changed",
    "miss-qml-file-changed",
    "miss-qml-import-changed",
)


def _files(directory: str) -> Iterator[tuple[str, bytes]]:
    """The relative path and content of every file qmlcachegen may read below directory, in a fixed order."""
    found = []
    for parent, _, names in os.walk(directory, followlinks=True):
        for name in names:
            if name == "qmldir" or name.endswith((".qmltypes", *_SCRIPTS)):
                path = os.path.join(parent, name)
                found.append((os.path.relpath(path, directory).replace(os.sep, "/"), path))
    for name, path in sorted(found):
        yield name, Path(path).read_bytes()


def _references(scripts: dict[str, bytes], qmldirs: dict[str, bytes]) -> dict[str, set[str]]:
    """The scripts that each script may refer to: all whose file or type name is a word in it."""
    named = collections.defaultdict(set)
    for name in scripts:
        # Foo.ui.qml is the type Foo, and a text that has "my-lib.js" has the word my
        if word := _WORD.search(posixpath.basename(name)):
            named[word[0]].add(name)
    for qmldir, data in qmldirs.items():
        for line in data.decode(errors="replace").splitlines():
            *words, file = line.split() or [""]
            script = posixpath.normpath(posixpath.join(posixpath.dirname(qmldir), file))
            if script in scripts:
                for word in words:
                    named[word].add(script)
    return {
        name: set().union(
            *(named[word] for word in named.keys() & _WORD.findall(data.decode(errors="replace")))
        )
        for name, data in scripts.items()
    }


def _reachable(start: str, references: dict[str, set[str]]) -> set[str]:
    reached = set(references[start])
    pending = list(reached)
    while pending:
        new = references[pending.pop()] - reached
        reached |= new
        pending += new
    return reached


def _update_stamps(manifest: Path, lines: list[str]) -> None:
    """Make Ninja revisit only files whose type information or transitive imports changed."""
    by_digest = dict(line.split("\t") for line in lines[2:])
    fallback = hashlib.sha256("\n".join(lines).encode()).hexdigest()
    for row in manifest.read_text(encoding="utf-8").splitlines():
        output, source = row.split("\t")
        stamp = Path(output)
        digest = _sha256_file(Path(source))
        key = "\n".join([*lines[:2], digest, by_digest.get(digest, fallback)])
        if not stamp.is_file() or stamp.read_text(encoding="utf-8") != key:
            _atomic_write(stamp, key)


def write_index(
    index: Path, project_dir: str, qt_dirs: list[str], manifest: Path | None = None
) -> bool:
    """Digest the import directories and report whether any compiler input changed."""
    types = hashlib.sha256()
    scripts: dict[str, bytes] = {}
    qmldirs: dict[str, bytes] = {}
    for directory in (project_dir, *qt_dirs):
        for name, data in _files(directory):
            if directory == project_dir and name.endswith(_SCRIPTS):
                scripts[name] = data
                continue
            if directory == project_dir and name.endswith("qmldir"):
                qmldirs[name] = data
            if name.endswith(".qmltypes"):
                data = _LINE_NUMBERS.sub(b"", data)
            types.update(f"{name}\0{hashlib.sha256(data).hexdigest()}\n".encode())

    digests = {name: hashlib.sha256(data).hexdigest() for name, data in scripts.items()}
    references = _references(scripts, qmldirs)
    lines = [types.hexdigest(), "\t".join(map(os.path.abspath, (project_dir, *qt_dirs)))]
    for name in scripts:
        imports = "".join(f"{n}\0{digests[n]}\n" for n in sorted(_reachable(name, references)))
        lines.append(f"{digests[name]}\t{hashlib.sha256(imports.encode()).hexdigest()}")
    if manifest:
        _update_stamps(manifest, lines)
    contents = ("\n".join(lines) + "\n").encode()
    if index.is_file() and index.read_bytes() == contents:
        return False
    _atomic_write(index, contents)
    return True


@dataclass
class _Run:
    """The arguments of a run that can be cached."""

    input_file: str
    output: str
    import_dirs: list[str]
    hashable: list[str]

    def outputs(self) -> list[Path]:
        suffixes = ["", ".aotstats"] if "--dump-aot-stats" in self.hashable else [""]
        return [Path(self.output + suffix) for suffix in suffixes]


def _parse(argv: list[str], prefixes: list[str]) -> _Run | None:
    """The run that argv describes, or None if it may depend on something the key would not cover."""
    output = ""
    inputs: list[str] = []
    import_dirs: list[str] = []
    qmldirs: list[str] = []
    hashable: list[str] = []
    args = iter(argv)
    for arg in args:
        if arg == "-o":
            output = next(args, "")
        elif arg == "-I":
            import_dirs.append(os.path.abspath(next(args, "")))
        elif arg == "-i":
            qmldirs.append(os.path.abspath(next(args, "")))
            hashable += [arg, _normalize_basedir(qmldirs[-1], prefixes)]
        elif arg == "--resource":
            hashable += [arg, _sha256_file_normalized(Path(next(args, "")), prefixes)]
        elif arg == "--resource-path":
            hashable += [arg, next(args, "")]
        elif arg.startswith("--module-id=") or (arg.startswith("--") and "=" not in arg):
            hashable.append(arg)
        elif arg.startswith(("-", "@")):
            return None
        else:
            inputs.append(arg)
    indexed = all(any(Path(q).is_relative_to(d) for d in import_dirs) for q in qmldirs)
    # Without --bare, qmlcachegen also searches directories of its own choice
    if not output or len(inputs) != 1 or "--bare" not in hashable or not indexed:
        return None
    if not inputs[0].endswith(_SCRIPTS):
        return None
    hashable.append(_normalize_basedir(inputs[0], prefixes))
    return _Run(inputs[0], output, import_dirs, hashable)


def _look_up(index: Path, import_dirs: list[str], input_digest: str) -> tuple[str, str] | None:
    """The digests of the types and of the files the input refers to, or None if it isn't indexed."""
    types, indexed_dirs, *scripts = index.read_text(encoding="utf-8").splitlines()
    if indexed_dirs.split("\t") != import_dirs:
        return None
    for line in scripts:
        if line.startswith(input_digest):
            return types, line.partition("\t")[2]
    return None


def _explain_miss(cache_dir: Path, recent: Path, key: str, parts: list[str]) -> tuple[str, str]:
    previous = _index_read(recent)
    if not previous:
        return "miss-qml-first-seen", ""
    if key in previous:
        return "miss-cache-evicted", ""
    old = _read_key_parts(cache_dir, previous[-1])
    if old is None:
        return "miss-history-evicted", ""
    for reason, before, now in zip(_KEY_PARTS, old, parts, strict=False):
        if before != now:
            return reason, ""
    fixed = len(_KEY_PARTS)
    return "miss-qml-args-changed", _describe_args_change(old[fixed:], parts[fixed:])


def _restore(entry: Path, outputs: list[Path]) -> None:
    basedir = os.environ.get("MOCCACHE_BASEDIR", "").rstrip("/\\")
    contents = zlib.decompress((entry / _OUTPUTS).read_bytes()).split(b"\0")
    for path, data in zip(outputs, contents, strict=False):
        restored = data.replace(_BASEDIR_TOKEN.encode(), basedir.encode())
        # Ninja revisits all importers on an index change. Keep unchanged C++ out of the rebuild.
        if not path.is_file() or path.read_bytes() != restored:
            path.write_bytes(restored)
    with contextlib.suppress(OSError):
        os.utime(entry / _OUTPUTS)  # refresh LRU recency


def _store(entry: Path, outputs: list[Path], prefixes: list[str], parts: list[str]) -> bool:
    # qmlcachegen writes no statistics for JavaScript files
    contents = [path.read_bytes() for path in outputs if path.is_file()]
    if any(b"\0" in data for data in contents):
        return False
    if prefixes:
        pattern = re.compile(_basedir_pattern(tuple(prefixes)).encode())
        contents = [pattern.sub(_BASEDIR_TOKEN.encode(), data) for data in contents]
    _atomic_write(entry / _OUTPUTS, zlib.compress(b"\0".join(contents), 1))
    _atomic_write(entry / "keyinfo", "\n".join(parts) + "\n")
    return True


def _run_real(tool: str, argv: list[str]) -> int:
    import subprocess

    return subprocess.run([tool, *argv]).returncode


def qmlcachegen_main(argv: list[str]) -> int:
    if len(argv) < 2:
        print("moccache: --qmlcachegen requires a program and an index", file=sys.stderr)
        return 2
    tool, index, *argv = argv
    if os.environ.get("MOCCACHE_DISABLE"):
        return _run_real(tool, argv)

    cache_dir = _cache_dir()
    prefixes = _basedir_prefixes()
    try:
        run = _parse(argv, prefixes)
        if run is None:
            return _run_real(tool, argv)
        input_digest = _sha256_file(Path(run.input_file))
        digests = _look_up(Path(index), run.import_dirs, input_digest)
        identity = _moc_identity(Path(tool), cache_dir)
    except (OSError, ValueError):
        return _run_real(tool, argv)
    if digests is None:
        _log_stat(cache_dir, "miss-qml-uncacheable", run.input_file, "not in the index")
        return _run_real(tool, argv)

    types, imports = digests
    parts = [identity, types, input_digest, imports, *run.hashable]
    key = hashlib.sha256("\0".join(parts).encode()).hexdigest()
    entry = cache_dir / key[:2] / key
    recent = _index_path(cache_dir, run.input_file, prefixes)
    if entry.is_dir():
        try:
            _restore(entry, run.outputs())
            _log_stat(cache_dir, "hit-qml", run.input_file)
            return 0
        except (OSError, zlib.error):
            reason = ("miss-cache-unreadable", "")
    elif os.environ.get("MOCCACHE_STATS"):
        reason = _explain_miss(cache_dir, recent, key, parts)
    else:
        reason = ("miss", "")

    import subprocess

    # A changed import can produce byte-identical C++. Let Ninja restat skip its compilation.
    previous = {}
    for path in run.outputs():
        with contextlib.suppress(OSError):
            previous[path] = (path.stat(), _sha256_file(path))
    result = subprocess.run([tool, *argv], capture_output=True)
    sys.stdout.buffer.write(result.stdout)
    sys.stderr.buffer.write(result.stderr)
    if result.returncode != 0:
        return result.returncode
    for path, (stat, digest) in previous.items():
        with contextlib.suppress(OSError):
            if _sha256_file(path) == digest:
                os.utime(path, ns=(stat.st_atime_ns, stat.st_mtime_ns))
    stored = False
    if not result.stdout and not result.stderr:
        with contextlib.suppress(OSError):  # a failed cache write must not fail the build
            # An input edited meanwhile may not be the one compiled
            if _sha256_file(Path(run.input_file)) == input_digest:
                stored = _store(entry, run.outputs(), prefixes, parts)
                _index_add(recent, key)
    kind, detail = reason if stored else ("miss-qml-uncacheable", "printed messages or not stored")
    _log_stat(cache_dir, kind, run.input_file, detail)
    if os.environ.get("MOCCACHE_MAX_SIZE"):
        from .trim import maybe_auto_trim

        maybe_auto_trim(cache_dir)
    return 0


def index_main(argv: list[str]) -> int:
    launcher = None
    if argv[:1] == ["--launcher"] and len(argv) >= 2:
        launcher = Path(argv[1])
        argv = argv[2:]
    manifest = None
    if argv[:1] == ["--inputs"] and len(argv) >= 2:
        manifest = Path(argv[1])
        argv = argv[2:]
    if len(argv) < 2:
        print("moccache: --index-qml requires a file and an import directory", file=sys.stderr)
        return 2
    index = Path(argv[0])
    try:
        if not write_index(index, argv[1], argv[2:], manifest) or manifest:
            return 0
    except OSError as error:
        # Without an index, the build runs qmlcachegen itself
        print(f"moccache: not caching qmlcachegen: {error}", file=sys.stderr)
        index.unlink(missing_ok=True)
    if launcher:
        launcher.touch()
    return 0
