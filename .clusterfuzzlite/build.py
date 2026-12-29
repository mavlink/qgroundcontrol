#!/usr/bin/env python3
"""Build the MAVLink, compression and GPS fuzzers and their seed corpora in the ClusterFuzzLite environment."""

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
        [*compiler, "-DQGC_MAVLINK_SEED_GENERATOR", str(fuzzer), "-o", str(generator)],
        check=True,
    )
    corpus = work / "mavlink-corpus"
    corpus.mkdir(parents=True, exist_ok=True)
    seed = corpus / "heartbeat"
    subprocess.run([str(generator), str(seed)], check=True)
    write_seed_corpus(output, name, corpus)
    shutil.copyfile(fuzzer.with_suffix(".dict"), output / f"{name}.dict")


def configure_with_qt(project: Path, binaries: Path, *options: str) -> None:
    # Qt is built with libstdc++, and its functions that take standard types link with no other
    flags = [flag for flag in shlex.split(os.environ["CXXFLAGS"]) if flag != "-stdlib=libc++"]
    subprocess.run(
        [
            "cmake",
            "-S",
            str(project),
            "-B",
            str(binaries),
            "-G",
            "Ninja",
            "-DCMAKE_BUILD_TYPE=None",
            f"-DCMAKE_PREFIX_PATH={os.environ['QT_ROOT_DIR']}",
            f"-DCPM_SOURCE_CACHE={binaries.parent / 'cpm'}",
            f"-DCMAKE_RUNTIME_OUTPUT_DIRECTORY={binaries / 'bin'}",
            # RPATH and not RUNPATH: the libraries copied beside the fuzzers find each other through it
            "-DCMAKE_BUILD_WITH_INSTALL_RPATH=ON",
            "-DCMAKE_INSTALL_RPATH=$ORIGIN/lib",
            "-DCMAKE_EXE_LINKER_FLAGS=-Wl,--disable-new-dtags",
            *options,
        ],
        check=True,
        env=os.environ | {"CXXFLAGS": shlex.join(flags)},
    )


def qt_environment() -> dict[str, str]:
    return os.environ | {"LD_LIBRARY_PATH": str(Path(os.environ["QT_ROOT_DIR"]) / "lib")}


def ship_with_libraries(fuzzer: Path, output: Path) -> None:
    (output / "lib").mkdir(exist_ok=True)
    shutil.copy(fuzzer, output / fuzzer.name)
    loaded = subprocess.run(
        ["ldd", str(fuzzer)],
        check=True,
        env=qt_environment(),
        capture_output=True,
        text=True,
    ).stdout
    if "not found" in loaded:
        raise ValueError(f"{fuzzer.name} lacks a library:\n{loaded}")
    for library, path in re.findall(r"^\s*(\S+) => (/\S+)", loaded, re.MULTILINE):
        if not RUNNER_LIBRARIES.fullmatch(library):
            shutil.copy(path, output / "lib" / library)


def build_compression(source: Path, work: Path, output: Path) -> None:
    tests = source / "qgroundcontrol/test/Utilities/Compression"
    binaries = work / "compression"
    configure_with_qt(
        tests / "Fuzz/Standalone",
        binaries,
        "-DQGC_COMPRESSION_LIBFUZZER=ON",
        # The runner refuses an AddressSanitizer build that has UBSan as well
        "-DQGC_COMPRESSION_FUZZ_SANITIZERS=address",
    )
    smoke = "qgc_compression_fuzz_smoke"
    fuzzers = ("qgc_compression_stream_fuzzer", "qgc_compression_extraction_fuzzer")
    subprocess.run(["cmake", "--build", str(binaries), "--target", smoke, *fuzzers], check=True)

    corpus = work / "compression-corpus"
    subprocess.run(
        [str(binaries / "bin" / smoke), str(tests), "--write-corpus", str(corpus)],
        check=True,
        env=qt_environment(),
    )
    for name in fuzzers:
        ship_with_libraries(binaries / "bin" / name, output)
        write_seed_corpus(output, name, corpus)
        # The targets pass over an input that is larger. An xz stream may declare a dictionary of 4 GiB, which
        # liblzma allocates but fills only as far as data is decoded: rss_limit_mb still bounds what is used
        write_options(output, name, "max_len = 65536\nmalloc_limit_mb = 4200\n")


def build_gps(source: Path, work: Path, output: Path) -> None:
    tests = source / "qgroundcontrol/test/GPS"
    binaries = work / "gps"
    configure_with_qt(
        tests / "Standalone",
        binaries,
        "-DBUILD_SHARED_LIBS=OFF",
        "-DQGC_NO_SERIAL_LINK=ON",
        "-DQGC_GPS_LIBFUZZER=ON",
        "-DQGC_GPS_FUZZ_SANITIZERS=address",
    )
    # The largest input of each: a few receiver messages, an RTCM payload, an HTTP response
    protocol, msm, http = (
        "QGCGPSProtocolFuzz",
        "QGCRTCMMsmFuzz",
        "ntrip_http_decoder_fuzzer",
    )
    lengths = {protocol: 8192, msm: 1023, http: 4096}
    subprocess.run(["cmake", "--build", str(binaries), "--target", *lengths], check=True)
    for name, length in lengths.items():
        ship_with_libraries(binaries / "bin" / name, output)
        write_options(output, name, f"max_len = {length}\n")
    seeds = binaries / "ProtocolFuzz"
    write_seed_corpus(output, protocol, seeds / "corpus", seeds / "fixture-seeds")
    shutil.copyfile(tests / "NTRIP/HTTP/Fuzz/NTRIPHttpDecoderFuzzer.dict", output / f"{http}.dict")


def write_options(output: Path, name: str, options: str) -> None:
    (output / f"{name}.options").write_text(f"[libfuzzer]\n{options}", encoding="utf-8")


def write_seed_corpus(output: Path, name: str, *corpora: Path) -> None:
    with zipfile.ZipFile(
        output / f"{name}_seed_corpus.zip", "w", compression=zipfile.ZIP_DEFLATED
    ) as archive:
        for corpus in corpora:
            for seed in sorted(corpus.iterdir()):
                archive.write(seed, arcname=f"{corpus.name}-{seed.name}")


def main() -> int:
    try:
        directories = [Path(os.environ[key]) for key in ("SRC", "WORK", "OUT")]
        build_mavlink(*directories)
        build_compression(*directories)
        build_gps(*directories)
        return 0
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        print(f"Fuzzer build failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
