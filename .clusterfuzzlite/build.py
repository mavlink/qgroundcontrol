#!/usr/bin/env python3
"""Build the MAVLink and compression fuzzers and their seed corpora in the ClusterFuzzLite environment."""

from __future__ import annotations

import os
import re
import shlex
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

from read_mavlink_config import read_default

# What the image that runs the fuzzers has, of the libraries that they load
RUNNER_LIBRARIES = re.compile(r"(ld-linux.*|lib(c|dl|gcc_s|m|pthread|resolv|rt|stdc\+\+))\.so\.\d+")


def build_mavlink(source: Path, work: Path, output: Path) -> None:
    config = source / "qgroundcontrol/cmake/CustomOptions.cmake"
    dialect = read_default(config, "DIALECT")
    version = read_default(config, "VERSION")
    generated = work / "mavlink-include/mavlink"
    fuzzer = source / "qgroundcontrol/test/Fuzz/MAVLinkParserFuzzer.cc"
    name = "mavlink_parser_fuzzer"
    subprocess.run(
        [
            sys.executable,
            "-S",
            "-m",
            "pymavlink.tools.mavgen",
            "--no-validate",
            "--lang=C",
            f"--wire-protocol={version}",
            "--output",
            str(generated),
            str(source / f"mavlink/message_definitions/v1.0/{dialect}.xml"),
        ],
        check=True,
        env=os.environ | {"PYTHONPATH": str(source / "mavlink")},
    )
    compiler = [
        os.environ["CXX"],
        *shlex.split(os.environ["CXXFLAGS"]),
        "-std=c++20",
        f"-I{generated}",
        f"-I{generated / dialect}",
    ]
    subprocess.run(
        [
            *compiler,
            str(fuzzer),
            *shlex.split(os.environ["LIB_FUZZING_ENGINE"]),
            "-o",
            str(output / name),
        ],
        check=True,
    )
    generator = work / "mavlink_seed_generator"
    subprocess.run(
        [*compiler, "-DQGC_MAVLINK_SEED_GENERATOR", str(fuzzer), "-o", str(generator)], check=True
    )
    corpus = work / "mavlink-corpus"
    corpus.mkdir(parents=True, exist_ok=True)
    seed = corpus / "heartbeat"
    subprocess.run([str(generator), str(seed)], check=True)
    write_seed_corpus(output, name, corpus)
    shutil.copyfile(fuzzer.with_suffix(".dict"), output / f"{name}.dict")


def build_compression(source: Path, work: Path, output: Path) -> None:
    qt_libraries = Path(os.environ["QT_ROOT_DIR"]) / "lib"
    tests = source / "qgroundcontrol/test/Utilities/Compression"
    binaries = work / "compression"
    # Qt is built with libstdc++, and its functions that take standard types link with no other
    flags = [flag for flag in shlex.split(os.environ["CXXFLAGS"]) if flag != "-stdlib=libc++"]
    subprocess.run(
        [
            "cmake",
            "-S",
            str(tests / "Fuzz/Standalone"),
            "-B",
            str(binaries),
            "-G",
            "Ninja",
            "-DCMAKE_BUILD_TYPE=None",
            f"-DCMAKE_PREFIX_PATH={qt_libraries.parent}",
            f"-DCPM_SOURCE_CACHE={work / 'cpm'}",
            "-DQGC_COMPRESSION_LIBFUZZER=ON",
            # The runner refuses an AddressSanitizer build that has UBSan as well
            "-DQGC_COMPRESSION_FUZZ_SANITIZERS=address",
            f"-DCMAKE_RUNTIME_OUTPUT_DIRECTORY={binaries / 'bin'}",
            # RPATH and not RUNPATH: the libraries copied beside the fuzzers find each other through it
            "-DCMAKE_BUILD_WITH_INSTALL_RPATH=ON",
            "-DCMAKE_INSTALL_RPATH=$ORIGIN/lib",
            "-DCMAKE_EXE_LINKER_FLAGS=-Wl,--disable-new-dtags",
        ],
        check=True,
        env=os.environ | {"CXXFLAGS": shlex.join(flags)},
    )
    smoke = "qgc_compression_fuzz_smoke"
    fuzzers = ("qgc_compression_stream_fuzzer", "qgc_compression_extraction_fuzzer")
    subprocess.run(["cmake", "--build", str(binaries), "--target", smoke, *fuzzers], check=True)

    environment = os.environ | {"LD_LIBRARY_PATH": str(qt_libraries)}
    corpus = work / "compression-corpus"
    subprocess.run(
        [str(binaries / "bin" / smoke), str(tests), "--write-corpus", str(corpus)],
        check=True,
        env=environment,
    )
    (output / "lib").mkdir(exist_ok=True)
    for name in fuzzers:
        fuzzer = binaries / "bin" / name
        shutil.copy(fuzzer, output / name)
        write_seed_corpus(output, name, corpus)
        # The targets pass over an input that is larger. An xz stream may declare a dictionary of 4 GiB, which
        # liblzma allocates but fills only as far as data is decoded: rss_limit_mb still bounds what is used
        (output / f"{name}.options").write_text(
            "[libfuzzer]\nmax_len = 65536\nmalloc_limit_mb = 4200\n", encoding="utf-8"
        )
        loaded = subprocess.run(
            ["ldd", str(fuzzer)], check=True, env=environment, capture_output=True, text=True
        ).stdout
        if "not found" in loaded:
            raise ValueError(f"{name} lacks a library:\n{loaded}")
        for library, path in re.findall(r"^\s*(\S+) => (/\S+)", loaded, re.MULTILINE):
            if not RUNNER_LIBRARIES.fullmatch(library):
                shutil.copy(path, output / "lib" / library)


def write_seed_corpus(output: Path, name: str, corpus: Path) -> None:
    with zipfile.ZipFile(
        output / f"{name}_seed_corpus.zip", "w", compression=zipfile.ZIP_DEFLATED
    ) as archive:
        for seed in sorted(corpus.iterdir()):
            archive.write(seed, arcname=seed.name)


def main() -> int:
    try:
        directories = [Path(os.environ[key]) for key in ("SRC", "WORK", "OUT")]
        build_mavlink(*directories)
        build_compression(*directories)
        return 0
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        print(f"Fuzzer build failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
