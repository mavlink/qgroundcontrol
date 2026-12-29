"""moccache hot path: cache-key computation, hit validation and the miss path.

Everything a moc run needs lives here; see the package docstring for usage.
"""

from __future__ import annotations

import contextlib
import functools
import hashlib
import os
import re
import stat
import sys
import time
from pathlib import Path

# subprocess, shutil, tempfile and the trim and stats submodules are imported
# where they are needed: a hit never needs them, and the imports are a
# measurable share of a hit's runtime.

# moc's framework lookup and the cost of its failed lookups are specific to macOS hosts.
_HOST_IS_MACOS = sys.platform == "darwin"

# Options whose value is a separate following argument.
_VALUE_OPTS = {
    "-o",
    "--include",
    "--dep-file-path",
    "--dep-file-rule-name",
    "-F",
    "-M",
    "--collect-json",
    "-b",
    "-f",
    "-p",
    "-n",
    "--compiler-flavor",
    "-t",
    "-A",
    "--json-output",
}


_LIBCXX_DIR = re.compile(r".*/c\+\+/[^/]+")


def is_libcxx_dir(directory: str) -> bool:
    return _LIBCXX_DIR.fullmatch(directory) is not None


def _libcxx_first(argv: list[str]) -> list[str]:
    """argv with libc++'s -I directories ahead of the others.

    Most headers moc reads are libc++'s, and AUTOMOC lists its directories after about 200 others.
    macOS serializes the failed lookups in those, which made up most of a clean build (#15692).
    Keep moc's original search order if a project or vendor header could be hidden.
    """
    first = [a for a in argv if a.startswith("-I") and is_libcxx_dir(a[2:])]
    if not first or any(a == "-I" or a.startswith("@") for a in argv):
        return argv
    from .include_order import can_search_libcxx_first

    if not can_search_libcxx_first([a[2:] for a in argv if a.startswith("-I")]):
        return argv
    rest = [a for a in argv if a not in first]
    at = next((i for i, a in enumerate(rest) if a.startswith("-I")), 0)
    return [*rest[:at], *first, *rest[at:]]


def _expand_response_files(argv: list[str]) -> list[str]:
    """Expand CMake AUTOMOC response files for cache-key parsing."""
    expanded: list[str] = []
    for arg in argv:
        if not arg.startswith("@") or len(arg) == 1:
            expanded.append(arg)
            continue
        try:
            expanded.extend(Path(arg[1:]).read_text(encoding="utf-8").splitlines())
        except (OSError, UnicodeError):
            expanded.append(arg)
    return expanded


def _sha256_file(path: Path) -> str:
    return _sha256_file_stat(path)[0]


def _sha256_file_stat(path: Path) -> tuple[str, os.stat_result]:
    """Hash path and fstat the same open file, so both describe one version of it."""
    with path.open("rb") as f:
        st = os.fstat(f.fileno())
        return hashlib.file_digest(f, "sha256").hexdigest(), st


def _sha256_file_normalized(path: Path, prefixes: list[str]) -> str:
    """Hash file content with build-dir paths rewritten to the basedir token.

    Needed for force-included files like moc_predefs.h, which embed the build
    dir (e.g. QT_TESTCASE_BUILDDIR) and would otherwise hash differently per
    tree.
    """
    if not prefixes:
        return _sha256_file(path)
    # Whole-file read is deliberate: the only caller passes AUTOMOC's
    # moc_predefs.h (a few KB), so streaming isn't worth the complexity.
    data = path.read_bytes()
    pattern = _basedir_pattern(tuple(prefixes))
    data = re.sub(pattern.encode(), _BASEDIR_TOKEN.encode(), data)
    return hashlib.sha256(data).hexdigest()


# `moc --version` memo, beside the ?? entry shards (the only things trimming
# and size accounting ever walk). Bounded because a few Qt installs may share
# one cache dir.
_MOC_VERSIONS_FILE = "moc-versions"
_MOC_VERSIONS_MAX = 8


def _read_moc_versions(path: Path) -> dict[str, tuple[int, int, str]]:
    """{resolved moc path: (mtime_ns, size, version)}; empty if missing or unreadable."""
    try:
        lines = path.read_text(encoding="utf-8").split("\n")
    except (OSError, UnicodeDecodeError):
        return {}
    versions: dict[str, tuple[int, int, str]] = {}
    for line in lines[:-1]:  # the last element is "" or an unterminated, partial line
        fields = line.split("\t")
        if len(fields) != 4 or not fields[3]:
            continue
        try:
            versions[fields[0]] = (int(fields[1]), int(fields[2]), fields[3])
        except ValueError:
            continue
    return versions


def _moc_identity(moc: Path, cache_dir: Path) -> str:
    """moc's --version output (else its mtime:size), memoized per moc binary.

    moc is only asked again when its resolved path, mtime or size differ from
    the memo's. The memo is best effort: when missing, corrupt or unwritable,
    moc is asked; concurrent updates may drop an entry, costing one more ask.
    """
    st = moc.stat()
    resolved = os.path.realpath(moc)
    memo = cache_dir / _MOC_VERSIONS_FILE
    versions = _read_moc_versions(memo)
    known = versions.get(resolved)
    if known is not None and known[:2] == (st.st_mtime_ns, st.st_size):
        return known[2]
    import subprocess

    try:
        version = subprocess.run(
            [str(moc), "--version"], capture_output=True, text=True, check=True
        ).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        version = ""
    if not version:
        # Not memoized, so a transient failure doesn't stick.
        return f"{st.st_mtime_ns}:{st.st_size}"
    # Tabs, newlines or undecodable path bytes would corrupt the memo's format.
    if resolved.isprintable() and version.isprintable():
        versions.pop(resolved, None)
        versions[resolved] = (st.st_mtime_ns, st.st_size, version)
        recent = list(versions.items())[-_MOC_VERSIONS_MAX:]
        with contextlib.suppress(OSError):
            _atomic_write(memo, "".join(f"{p}\t{m}\t{s}\t{v}\n" for p, (m, s, v) in recent))
    return version


def _parse_args(argv: list[str]):
    """Return (output, input_file, dep_file_path, wants_dep_file, wants_json,
    hashable_args, include_files)."""
    output = None
    dep_file_path = None
    wants_dep_file = False
    wants_json = False
    hashable: list[str] = []
    positional: list[str] = []
    include_files: list[str] = []
    i = 0
    while i < len(argv):
        a = argv[i]
        if a == "-o" or a == "--output":
            i += 1
            if i < len(argv):
                output = argv[i]
        elif a == "--output-dep-file":
            wants_dep_file = True
        elif a == "--output-json":
            wants_json = True
            hashable.append(a)
        elif a == "--dep-file-path":
            wants_dep_file = True
            i += 1
            if i < len(argv):
                dep_file_path = argv[i]
        elif a == "--include":
            # Force-included files (e.g. AUTOMOC's moc_predefs.h) live in the
            # build dir, so their *path* varies across build trees. Key on
            # their content instead (with build-dir paths inside the content
            # rewritten to a token); the path is excluded from the key.
            i += 1
            if i < len(argv):
                include_files.append(argv[i])
                p = Path(argv[i])
                content_id = (
                    _sha256_file_normalized(p, _basedir_prefixes()) if p.is_file() else argv[i]
                )
                hashable.append("--include")
                hashable.append(content_id)
        elif a in _VALUE_OPTS:
            hashable.append(a)
            i += 1
            if i < len(argv):
                hashable.append(argv[i])
        elif a.startswith("-") and a != "-":
            hashable.append(a)
        else:
            positional.append(a)
            hashable.append(a)
        i += 1
    input_file = positional[-1] if positional else None
    return output, input_file, dep_file_path, wants_dep_file, wants_json, hashable, include_files


def _parse_dep_file(text: str) -> list[str]:
    """Parse a Make-style dep file into a list of dependency paths."""
    # Strip line continuations, then split on the first unescaped ':'.
    text = text.replace("\\\n", " ").replace("\\\r\n", " ")
    colon = -1
    i = 0
    while i < len(text):
        if text[i] == ":" and (i + 1 >= len(text) or text[i + 1] in " \t\n\r"):
            colon = i
            break
        i += 1
    deps_part = text[colon + 1 :] if colon >= 0 else text
    # Unescape "\ " (escaped spaces in paths) by tokenizing manually.
    deps: list[str] = []
    cur: list[str] = []
    j = 0
    while j < len(deps_part):
        c = deps_part[j]
        if c == "\\" and j + 1 < len(deps_part) and deps_part[j + 1] == " ":
            cur.append(" ")
            j += 2
            continue
        if c in " \t\n\r":
            if cur:
                deps.append("".join(cur))
                cur = []
        else:
            cur.append(c)
        j += 1
    if cur:
        deps.append("".join(cur))
    return deps


def _atomic_copy(src: Path, dst: Path) -> None:
    import shutil
    import tempfile

    dst.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=str(dst.parent), prefix=".moccache-")
    os.close(fd)
    try:
        shutil.copyfile(src, tmp)
        os.replace(tmp, dst)
    except BaseException:
        with contextlib.suppress(OSError):
            os.unlink(tmp)
        raise


def _atomic_write(dst: Path, data: str | bytes) -> None:
    """Replace dst with data, text as UTF-8/LF independent of the platform locale."""
    dst.parent.mkdir(parents=True, exist_ok=True)
    # A pid-unique name instead of tempfile.mkstemp keeps tempfile off the hit path
    tmp = str(dst.parent / f".moccache-{os.getpid()}-{dst.name}")
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL | getattr(os, "O_BINARY", 0)
    fd = os.open(tmp, flags, 0o600)
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data.encode() if isinstance(data, str) else data)
        os.replace(tmp, dst)
    except BaseException:
        with contextlib.suppress(OSError):
            os.unlink(tmp)
        raise


def _make_escape(path: str) -> str:
    return path.replace(" ", "\\ ")


def _append_line(path: Path, line: str) -> None:
    """Append one line in a single write that the OS places at the end of the file.

    Such writes are atomic on local filesystems, so concurrent processes cannot
    interleave or clobber each other's lines; buffered text I/O gives no such
    guarantee. (Lines over PIPE_BUF, 4 KiB on POSIX, lose it too.)
    """
    path.parent.mkdir(parents=True, exist_ok=True)
    data = (line + "\n").encode("utf-8")
    if sys.platform == "win32":
        _win32_append(path, data)
        return
    fd = os.open(path, os.O_WRONLY | os.O_APPEND | os.O_CREAT, 0o600)
    try:
        os.write(fd, data)
    finally:
        os.close(fd)


if sys.platform == "win32":
    import _winapi

    _FILE_APPEND_DATA = 0x4
    _FILE_SHARE_ALL = 0x7
    _OPEN_ALWAYS = 4

    def _win32_append(path: Path, data: bytes) -> None:
        """Append through a handle that can only append.

        O_APPEND does not do: the C runtime seeks to the end and then writes, so
        concurrent writers overwrite each other. _winapi is already loaded, unlike ctypes.
        """
        handle = _winapi.CreateFile(
            str(path), _FILE_APPEND_DATA, _FILE_SHARE_ALL, 0, _OPEN_ALWAYS, 0, 0
        )
        try:
            _winapi.WriteFile(handle, data)
        finally:
            _winapi.CloseHandle(handle)


_BASEDIR_TOKEN = "<<MOCCACHE_BASEDIR>>"


def _basedir_prefixes() -> list[str]:
    """Build-dir spellings to rewrite (raw and resolved), longest first."""
    raw = os.environ.get("MOCCACHE_BASEDIR", "").rstrip("/\\")
    if not raw:
        return []
    prefixes = {raw}
    with contextlib.suppress(OSError):
        prefixes.add(os.path.realpath(raw))
    return sorted(prefixes, key=len, reverse=True)


@functools.lru_cache(maxsize=8)
def _basedir_pattern(prefixes: tuple[str, ...]) -> str:
    """Regex matching a prefix only at a path-component boundary.

    A positive lookahead requires the prefix to be followed by a character
    that actually terminates a path in moc args / C headers (end-of-string,
    path separator, quote, whitespace, backslash). Anything else — including
    uncommon-but-legal filename chars like + or @ — extends a sibling name
    (/repo/build vs /repo/build2, build-old, build+1, ...) and must not match.
    """
    return "(?:" + "|".join(re.escape(p) for p in prefixes) + r")(?=$|[/\"'\s\\])"


def _normalize_basedir(s: str, prefixes: list[str]) -> str:
    if not prefixes:
        return s
    return re.sub(_basedir_pattern(tuple(prefixes)), _BASEDIR_TOKEN, s)


def _denormalize_basedir(s: str) -> str:
    if _BASEDIR_TOKEN not in s:
        return s
    raw = os.environ.get("MOCCACHE_BASEDIR", "").rstrip("/\\")
    return s.replace(_BASEDIR_TOKEN, raw) if raw else s


# A dependency's stat is recorded in the manifest only when the file's mtime
# and ctime are both at least this old when the manifest is written:
# rewritten again within one (possibly coarse) timestamp tick, a file can keep
# its whole stat while its content changes (git's "racy" case).
_STAT_RACY_WINDOW_NS = 2_000_000_000


def _stat_fields(st: os.stat_result) -> list[str]:
    """The stat recorded next to a dependency's hash.

    ctime catches content rewritten with its old mtime restored (archive
    re-extraction, cp -p), since no tool can set it. On Windows st_ctime_ns
    is the creation time instead, leaving mtime and size to catch writes.
    """
    return [str(st.st_mtime_ns), str(st.st_ctime_ns), str(st.st_size)]


def _manifest_line(dep: str, basedir_prefixes: list[str], racy_after_ns: int) -> str:
    """dep's manifest record: path, content hash and, when trustworthy, _stat_fields.

    The stat is left out for build-dir (tokenized) and relative paths, which
    name a different file in each build tree sharing the entry, and for files
    modified or changed at or after racy_after_ns.
    """
    digest, st = _sha256_file_stat(Path(dep))
    path = _normalize_basedir(dep, basedir_prefixes)
    if (
        path != dep
        or not os.path.isabs(dep)
        or max(st.st_mtime_ns, st.st_ctime_ns) >= racy_after_ns
    ):
        return f"{path}\t{digest}"
    return "\t".join([path, digest, *_stat_fields(st)])


def _dep_stat(dep: str) -> os.stat_result:
    """Stat dep the way _sha256_file_stat recorded it.

    On Windows, os.stat by path can report different times than os.fstat on an open handle
    (Python 3.12 reads cached directory metadata), so the comparison would never match there.
    """
    if os.name != "nt":
        return os.stat(dep)
    with open(dep, "rb") as f:
        return os.fstat(f.fileno())


def _dep_unchanged(dep: str, dep_hash: str, recorded_stat: list[str]) -> bool:
    """Whether dep still has the content hashed into the manifest.

    Re-hashing is skipped while dep's _stat_fields equal the recorded ones
    (empty for old-format or untrusted lines, which never match).
    """
    try:
        st = _dep_stat(dep)
    except (OSError, ValueError):
        return False
    if not stat.S_ISREG(st.st_mode):
        return False
    if recorded_stat == _stat_fields(st):
        return True
    return _sha256_file(Path(dep)) == dep_hash


def _write_dep_file(dst: Path, target: str, deps: list[str]) -> None:
    body = " \\\n  ".join(_make_escape(d) for d in deps)
    _atomic_write(dst, f"{_make_escape(target)}: \\\n  {body}\n")


_STAT_FIELD_BREAKERS = str.maketrans({"\t": " ", "\n": " ", "\r": " "})
_SHA256_HEX = re.compile(r"[0-9a-f]{64}")


def _log_stat(cache_dir: Path, what: str, input_file: str, detail: str = "") -> None:
    """Append a stats line; input_file is a moc input path or "" for non-input events."""
    if not os.environ.get("MOCCACHE_STATS"):
        return
    basedir = os.environ.get("MOCCACHE_BASEDIR", "")
    # Free-text fields must not be able to break the tab-separated record.
    input_file, basedir, detail = (
        s.translate(_STAT_FIELD_BREAKERS) for s in (input_file, basedir, detail)
    )
    with contextlib.suppress(OSError):
        _append_line(
            cache_dir / "stats.log",
            f"{what}\t{input_file}\t{time.time():.3f}\t{basedir}\t{detail}",
        )


# Per-input index of recent cache keys, used to reuse entries across include paths and explain misses.
_INDEX_MAX_KEYS = 8


def _index_path(cache_dir: Path, input_file: str, basedir_prefixes: list[str]) -> Path:
    ident = hashlib.sha256(
        _normalize_basedir(os.path.abspath(input_file), basedir_prefixes).encode()
    ).hexdigest()
    return cache_dir / "index" / ident[:2] / ident


def _index_read(path: Path) -> list[str]:
    """The newest _INDEX_MAX_KEYS distinct keys, oldest first."""
    try:
        raw = path.read_text(encoding="utf-8").split()
    except (OSError, UnicodeDecodeError):
        return []
    newest_first = list(dict.fromkeys(reversed(raw)))
    return newest_first[:_INDEX_MAX_KEYS][::-1]


# Compact once the append-only file grows well past what _index_read keeps.
_INDEX_COMPACT_LINES = _INDEX_MAX_KEYS * 8


def _index_add(path: Path, mkey: str) -> None:
    """Record mkey for this input.

    Append-only (see _append_line) so concurrent misses on the same header
    (parallel builds of sibling trees) never lose each other's keys the way
    a read-modify-write would. Compaction rewrites rarely enough that its
    small race window is acceptable for a diagnostics aid.
    """
    with contextlib.suppress(OSError):
        _append_line(path, mkey)
        if path.stat().st_size > _INDEX_COMPACT_LINES * (len(mkey) + 1):
            _atomic_write(path, "\n".join(_index_read(path)) + "\n")


def _read_key_parts(cache_dir: Path, mkey: str) -> list[str] | None:
    try:
        text = (cache_dir / mkey[:2] / mkey / "keyinfo").read_text(encoding="utf-8")
    except (OSError, UnicodeDecodeError):
        return None
    return text.splitlines()


def _split_args(args: list[str]) -> tuple[list[str], list[str]]:
    """Separate the content hashes of force-included files from the other arguments."""
    rest: list[str] = []
    predefs: list[str] = []
    for i, arg in enumerate(args):
        (predefs if i and args[i - 1] == "--include" else rest).append(arg)
    return rest, predefs


def _describe_args_change(old: list[str], new: list[str]) -> str:
    """The arguments that went and came; one inserted argument does not implicate those after it."""
    from collections import Counter

    gone = " ".join((Counter(old) - Counter(new)).elements())
    came = " ".join((Counter(new) - Counter(old)).elements())
    if gone and came:
        return f"{gone} -> {came}"
    if gone or came:
        return f"+{came}" if came else f"-{gone}"
    return "same arguments in another order"


def _diff_key_parts(old: list[str], new: list[str]) -> tuple[str, str]:
    """Classify how a previous key differs from the current one.

    Layout is [moc identity, *args, input sha, relpath]; args are compared
    after the fixed parts so the most legitimate cause wins.
    """
    if len(old) < 3 or len(new) < 3:
        return "miss-args-changed", "key layout changed"
    if old[0] != new[0]:
        return "miss-moc-version-changed", f"{old[0]} -> {new[0]}"
    if old[-2] != new[-2]:
        return "miss-header-changed", ""
    if old[-1] != new[-1]:
        return "miss-output-depth-differs", f"{old[-1]} -> {new[-1]}"
    old_args, old_predefs = _split_args(old[1:-2])
    new_args, new_predefs = _split_args(new[1:-2])
    if old_args == new_args and old_predefs != new_predefs:
        return "miss-predefs-changed", ""
    return "miss-args-changed", _describe_args_change(old_args, new_args)


def _explain_key_miss(
    cache_dir: Path, index: Path, mkey: str, key_parts: list[str]
) -> tuple[str, str]:
    """Reason for finding no entry at mkey, using the closest of the input's previous keys.

    A key with the same header content is always closer than one without: the header did not cause
    this miss, however many arguments changed.
    """
    from collections import Counter

    previous = _index_read(index)
    if not previous:
        return "miss-first-seen", ""
    if mkey in previous:
        return "miss-cache-evicted", ""
    best: tuple[tuple[bool, int], str, str] | None = None
    new_parts = Counter(key_parts)
    for old_key in reversed(previous):
        old_parts = _read_key_parts(cache_dir, old_key)
        if old_parts is None:
            continue
        kind, detail = _diff_key_parts(old_parts, key_parts)
        differing = (Counter(old_parts) - new_parts) + (new_parts - Counter(old_parts))
        distance = (old_parts[-2:-1] != key_parts[-2:-1], differing.total())
        if best is None or distance < best[0]:
            best = (distance, kind, detail)
    if best is None:
        return "miss-history-evicted", "previous entries evicted"
    return best[1], best[2]


def _is_complete(entry: Path, wants_json: bool) -> bool:
    names = ["manifest", "output.cpp", *(["output.json"] if wants_json else [])]
    return all((entry / name).is_file() for name in names)


def _validated_deps(manifest: Path) -> tuple[list[str] | None, tuple[str, str]]:
    """The manifest's dependencies if none has changed, else None and the reason for the miss."""
    deps: list[str] = []
    try:
        for line in manifest.read_text(encoding="utf-8").splitlines():
            # path<TAB>sha256, optionally followed by <TAB>mtime_ns<TAB>ctime_ns<TAB>size.
            fields = line.split("\t")
            if len(fields) not in (2, 5) or not fields[0] or not _SHA256_HEX.fullmatch(fields[1]):
                return None, ("miss-cache-unreadable", "manifest malformed")
            dep = _denormalize_basedir(fields[0])
            if not _dep_unchanged(dep, fields[1], fields[2:]):
                return None, ("miss-include-changed", dep)
            deps.append(dep)
    except (OSError, UnicodeDecodeError):
        return None, ("miss-cache-unreadable", "manifest unreadable")
    return deps, ("", "")


# Ends an include directory whose frameworks moc searches, instead of the directory itself.
_FRAMEWORKS = "/*.framework"


def _searched_dirs(args: list[str]) -> list[str]:
    """args with -I<dir>/X.framework as what it means to moc on macOS: search all frameworks in <dir>.

    Only the first of several such arguments for one <dir> is kept, because it finds all there is.
    """
    if not _HOST_IS_MACOS:
        return args
    searched: list[str] = []
    for arg in args:
        if arg.startswith("-I") and arg.endswith(".framework"):
            arg = os.path.dirname(arg) + _FRAMEWORKS
            if arg in searched:
                continue
        searched.append(arg)
    return searched


def _candidate(directory: str, name: str) -> str:
    """The file moc looks for to find name in one of the _changed_include_dirs."""
    if not directory.endswith(_FRAMEWORKS):
        return f"{directory}/{name}"
    framework, _, header = name.partition("/")
    return f"{directory.removesuffix(_FRAMEWORKS)}/{framework}.framework/Headers/{header}"


def _changed_include_dirs(old: list[str], new: list[str]) -> list[str] | None:
    """The -I directories in only one of two keys, or None when the keys differ otherwise.

    The order of the arguments both keys have must match too, frameworks (-F) included.
    """
    old, new = _searched_dirs(old), _searched_dirs(new)
    changed = {a for a in {*old} ^ {*new} if a.startswith("-I") and len(a) > 2}
    if [a for a in old if a not in changed] != [a for a in new if a not in changed]:
        return None
    return [_denormalize_basedir(a[2:]) for a in changed]


# Every name moc may look up in the include path: #include and __has_include, and the file of a
# Q_PLUGIN_METADATA. Extra matches, as in comments, only make reuse rarer. Names given by a macro
# are missing on purpose, because moc does not resolve them.
# One pattern per literal prefix, which re finds several times faster than alternatives.
_LOOKED_UP_NAMES = [
    re.compile(prefix + rb"(?:/\*.*?\*/|[^\n<\"])*+[<\"]([^>\"\n]+)", re.DOTALL)
    for prefix in (b"include", b"INCLUDE", b"FILE")
]


def _looked_up_names(files: list[str]) -> set[str]:
    names: set[bytes] = set()
    for file in dict.fromkeys(files):
        text = Path(file).read_bytes().replace(b"\\\r\n", b"").replace(b"\\\n", b"")
        for pattern in _LOOKED_UP_NAMES:
            names.update(pattern.findall(text))
    return {os.fsdecode(name) for name in names}


def _find_equivalent(
    cache_dir: Path, index: Path, key_parts: list[str], sources: list[str], wants_json: bool
) -> tuple[Path, list[str]] | None:
    """A valid entry of this input whose include path finds the same files, and its dependencies.

    moc takes the first directory that has a file. A directory that has none of the names the
    input and its dependencies look up, found or not, therefore cannot matter, wherever it stands.
    `moc -E` would answer the same question, but takes longer than moc itself.
    *sources* are the files moc reads that are not in the manifest.
    """
    for old_key in reversed(_index_read(index)):
        old_parts = _read_key_parts(cache_dir, old_key)
        dirs = None if old_parts is None else _changed_include_dirs(old_parts, key_parts)
        entry = cache_dir / old_key[:2] / old_key
        if dirs is None or not _is_complete(entry, wants_json):
            continue
        deps, _ = _validated_deps(entry / "manifest")
        if deps is None:
            continue
        with contextlib.suppress(OSError, ValueError):
            names = _looked_up_names([*sources, *deps])
            if not any(os.path.isfile(_candidate(d, name)) for d in dirs for name in names):
                return entry, deps
    return None


def _store_entry(
    mdir: Path, output: Path, json_output: Path | None, manifest: str, key_parts: list[str]
) -> None:
    _atomic_copy(output, mdir / "output.cpp")
    if json_output is not None and json_output.is_file():
        _atomic_copy(json_output, mdir / "output.json")
    _atomic_write(mdir / "manifest", manifest)
    _atomic_write(mdir / "keyinfo", "\n".join(key_parts) + "\n")


def _cache_dir() -> Path:
    """Cache directory: $MOCCACHE_DIR, else <source tree>/.cache/moccache.

    The source-tree default matches the CMake-generated launcher so the
    --show-stats/--trim CLI works out-of-the-box after a normal build.
    """
    env = os.environ.get("MOCCACHE_DIR")
    if env:
        return Path(env)
    return Path(__file__).resolve().parents[2] / ".cache" / "moccache"


def main() -> int:
    argv = sys.argv[1:]
    if argv and argv[0] == "--trim":
        from .trim import trim_main

        return trim_main(argv[1:])
    if argv and argv[0] == "--show-stats":
        from .stats import show_stats_main

        return show_stats_main(argv[1:])
    if argv and argv[0] == "--zero-stats":
        from .stats import zero_stats_main

        return zero_stats_main(argv[1:])
    if argv and argv[0] == "--check-include-order":
        from .include_order import check_include_order_main

        return check_include_order_main(argv[1:])
    if argv and argv[0] == "--qmlcachegen":
        from .qml import qmlcachegen_main

        return qmlcachegen_main(argv[1:])
    if argv and argv[0] == "--index-qml":
        from .qml import index_main

        return index_main(argv[1:])
    real_moc = None
    if argv and argv[0] == "--real-moc":
        if len(argv) < 2:
            print("moccache: --real-moc requires a path", file=sys.stderr)
            return 2
        real_moc = Path(argv[1])
        argv = argv[2:]
    elif os.environ.get("MOCCACHE_MOC"):
        real_moc = Path(os.environ["MOCCACHE_MOC"])
    if real_moc is None or not real_moc.is_file():
        print("moccache: real moc not found (set MOCCACHE_MOC or use --real-moc)", file=sys.stderr)
        return 2
    if _HOST_IS_MACOS:
        argv = _libcxx_first(argv)

    def passthrough() -> int:
        import subprocess

        return subprocess.run([str(real_moc), *argv]).returncode

    if os.environ.get("MOCCACHE_DISABLE"):
        return passthrough()

    output, input_file, dep_file_path, wants_dep_file, wants_json, hashable, include_files = (
        _parse_args(_expand_response_files(argv))
    )
    if not output or not input_file or not Path(input_file).is_file():
        return passthrough()

    cache_dir = _cache_dir()
    basedir_prefixes = _basedir_prefixes()

    # Manifest key: moc identity + args (minus output/dep paths) + input content
    # + the input's path relative to the output dir. moc embeds that relative
    # path as an #include in its output, so trees whose output dirs sit at a
    # different depth must not share entries. Sibling build dirs (same depth)
    # yield the same relpath and still share. Build-dir paths in the args are
    # rewritten to a token so different build trees produce the same key.
    key_parts = [
        _moc_identity(real_moc, cache_dir),
        *(_normalize_basedir(a, basedir_prefixes) for a in hashable),
        _sha256_file(Path(input_file)),
        os.path.relpath(input_file, os.path.dirname(os.path.abspath(output)) or "."),
    ]
    h = hashlib.sha256()
    for part in key_parts:
        h.update(part.encode())
        h.update(b"\x00")
    mkey = h.hexdigest()
    mdir = cache_dir / mkey[:2] / mkey

    out_path = Path(output)
    dep_out = Path(dep_file_path) if dep_file_path else Path(str(out_path) + ".d")
    json_out = Path(str(out_path) + ".json")

    # --- Try for a hit ------------------------------------------------------
    index = _index_path(cache_dir, input_file, basedir_prefixes)
    miss_reason: tuple[str, str] | None = None
    entry = mdir
    deps: list[str] | None = None
    if _is_complete(mdir, wants_json):
        deps, miss_reason = _validated_deps(mdir / "manifest")
    elif mdir.is_dir():
        miss_reason = ("miss-cache-unreadable", "entry incomplete")
    else:
        sources = [input_file, *include_files]
        equivalent = _find_equivalent(cache_dir, index, key_parts, sources, wants_json)
        if equivalent is not None:
            entry, deps = equivalent
    if deps is not None:
        try:
            out_path.parent.mkdir(parents=True, exist_ok=True)
            out_path.write_bytes((entry / "output.cpp").read_bytes())
            if wants_dep_file:
                # Synthesize for this tree: the cached dep file references
                # the originating tree's output and moc_predefs.h paths.
                dep_list = list(dict.fromkeys([input_file, *include_files, *deps]))
                _write_dep_file(dep_out, output, dep_list)
            if wants_json:
                json_out.write_bytes((entry / "output.json").read_bytes())
            with contextlib.suppress(OSError):
                os.utime(entry / "manifest")  # refresh LRU recency
            if entry != mdir:
                # The next run then finds the entry by its key
                with contextlib.suppress(OSError, UnicodeDecodeError):
                    manifest = (entry / "manifest").read_text(encoding="utf-8")
                    json_source = json_out if wants_json else None
                    _store_entry(mdir, out_path, json_source, manifest, key_parts)
                    _index_add(index, mkey)
            _log_stat(cache_dir, "hit" if entry == mdir else "hit-include-path", input_file)
            return 0
        except OSError:
            miss_reason = ("miss-cache-unreadable", "")  # fall through to a real run

    # --- Miss: run real moc with dep-file capture ---------------------------
    if miss_reason is None:
        # Explaining costs up to _INDEX_MAX_KEYS keyinfo reads; skip when nobody is listening.
        if os.environ.get("MOCCACHE_STATS"):
            miss_reason = _explain_key_miss(cache_dir, index, mkey, key_parts)
        else:
            miss_reason = ("miss", "")
    tmp_dep = None
    cmd = [str(real_moc), *argv]
    if not wants_dep_file:
        import tempfile

        fd, tmp_dep = tempfile.mkstemp(suffix=".d", prefix="moccache-")
        os.close(fd)
        cmd += ["--output-dep-file", "--dep-file-path", tmp_dep]
    import subprocess

    try:
        rc = subprocess.run(cmd).returncode
        if rc != 0:
            return rc

        dep_src = Path(tmp_dep) if tmp_dep else dep_out
        try:
            dep_text = dep_src.read_text(encoding="utf-8")
        except (OSError, UnicodeDecodeError):
            _log_stat(cache_dir, "miss-uncacheable", input_file)
            return 0  # moc succeeded; just can't cache

        # Force-included files are keyed by content, so their (build-dir
        # specific) paths must stay out of the manifest. Build-dir dep paths
        # are stored token-relative so other trees can validate them.
        include_reals = {os.path.realpath(f) for f in include_files}
        racy_after_ns = time.time_ns() - _STAT_RACY_WINDOW_NS
        lines = []
        for dep in _parse_dep_file(dep_text):
            if Path(dep).is_file() and os.path.realpath(dep) not in include_reals:
                lines.append(_manifest_line(dep, basedir_prefixes, racy_after_ns))
        try:
            json_source = json_out if wants_json else None
            _store_entry(mdir, out_path, json_source, "\n".join(lines) + "\n", key_parts)
            _index_add(index, mkey)
        except OSError:
            pass  # cache write failure must not fail the build
        _log_stat(cache_dir, miss_reason[0], input_file, miss_reason[1])
        if os.environ.get("MOCCACHE_MAX_SIZE"):
            from .trim import maybe_auto_trim

            maybe_auto_trim(cache_dir)
        return 0
    finally:
        if tmp_dep:
            with contextlib.suppress(OSError):
                os.unlink(tmp_dep)
