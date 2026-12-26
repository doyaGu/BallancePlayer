"""Stage and verify a Windows Player component. Does not publish or run the game."""
import argparse
import os
import shutil
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import zipfile

import pefile

ROOT = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tests"))
from host_process import capture

TARGET = "virtools-windows-x86"
MACHINE_I386 = 0x14C


def require(ok, message):
    if not ok:
        raise ValueError(message)


def same_descriptor(left, right):
    # JSON booleans, integers and decimals must remain distinct.
    return json.dumps(left, sort_keys=True) == json.dumps(right, sort_keys=True)


def check_version(pe, version):
    v = pe.VS_FIXEDFILEINFO[0]
    for hi, lo in ((v.FileVersionMS, v.FileVersionLS), (v.ProductVersionMS, v.ProductVersionLS)):
        require((hi >> 16, hi & 65535, lo >> 16, lo & 65535) == version,
                "PE version differs from VERSION")


def verify_player(pe, expected):
    require(any(s.name == b"BP_GetHostInterface" for s in pe.DIRECTORY_ENTRY_EXPORT.symbols),
            "missing C entry point")
    sections = [s for s in pe.sections if s.Name.rstrip(b"\0") == b".bphost"]
    require(len(sections) == 1, "expected exactly one .bphost")
    desc = json.loads(sections[0].get_data().rstrip(b"\0"))
    require(same_descriptor(desc, expected), "static .bphost differs from runtime")
    deps = {imp.dll.lower() for imp in pe.DIRECTORY_ENTRY_IMPORT}
    require(b"sdl3.dll" not in deps, "unexpected SDL linkage")


def verify_zip(archive, files, expected, extracted):
    version = tuple(map(int, expected["version"].split(".")))
    with zipfile.ZipFile(archive) as package:
        require(sorted(package.namelist()) == sorted(files), "missing, duplicate or unexpected file")
        for name, source in files.items():
            path = Path(package.extract(name, extracted))
            require(path.stat().st_size and path.read_bytes() == source.read_bytes(),
                    f"archive differs from build stage or source: {name}")
            if path.suffix.lower() in (".exe", ".dll"):
                with pefile.PE(str(path)) as pe:
                    require(pe.FILE_HEADER.Machine == MACHINE_I386, f"wrong architecture: {name}")
                    check_version(pe, version)
                    require(not (pe.VS_FIXEDFILEINFO[0].FileFlags & 1), f"expected Release build: {name}")
                    if path.name == "Player.exe":
                        verify_player(pe, expected)


def resolve_runtime(directory):
    if directory is None:
        directory = next((Path(d) for d in os.get_exec_path() if d and
                          (Path(d) / "CK2.dll").is_file()), None)
    require(directory is not None, "provide --runtime-dir or add the engine Bin directory to PATH")
    for name in ("CK2.dll", "VxMath.dll"):
        require((directory / name).is_file(), f"missing runtime {directory / name}")
    return directory.resolve()


def verify_runtime(folder, directory, fixture, work):
    # Use only the extracted component and the selected engine pair for
    # matching, even when another CK2 is installed next to the build tests.
    for name in ("CK2.dll", "VxMath.dll"):
        shutil.copyfile(directory / name, folder / name)
    # Retail CK2 imports CKZlib. Keep the probe independent of an ambient
    # game PATH and never distribute these verification-only libraries.
    if (directory / "CKZlib.dll").is_file():
        shutil.copyfile(directory / "CKZlib.dll", folder / "CKZlib.dll")
    probe = folder / fixture.name
    shutil.copyfile(fixture, probe)
    exports = {}
    imports = []
    for path in sorted(folder.iterdir()):
        if path.suffix.lower() not in (".dll", ".exe"):
            continue
        with pefile.PE(str(path), fast_load=True) as pe:
            require(pe.FILE_HEADER.Machine == MACHINE_I386, f"wrong architecture: {path.name}")
            pe.parse_data_directories(directories=[0, 1, 13])  # exports, imports, delay imports
            if path.suffix.lower() == ".dll":
                symbols = getattr(pe, "DIRECTORY_ENTRY_EXPORT", None)
                exports[path.name.lower()] = {key for sym in (symbols.symbols if symbols else [])
                                             for key in (sym.name, sym.ordinal) if key is not None}
                print(path.name, hashlib.sha256(path.read_bytes()).hexdigest())
            for table in ("DIRECTORY_ENTRY_IMPORT", "DIRECTORY_ENTRY_DELAY_IMPORT"):
                for entry in getattr(pe, table, []):
                    library = entry.dll.decode("ascii").lower()
                    if library in ("ck2.dll", "vxmath.dll", "ckzlib.dll", "sdl3.dll"):
                        imports.extend((path.name, library, sym.name or sym.ordinal)
                                       for sym in entry.imports)
    for consumer, library, key in imports:
        require(library in exports and key in exports[library],
                f"{consumer}: missing import {library}!{key}")
    return capture(probe, work)


def checksum(path):
    return hashlib.sha256(path.read_bytes()).hexdigest() + "  " + path.name + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", nargs="?", choices=[TARGET], default=TARGET)
    parser.add_argument("--build", type=Path, default=Path("build"))
    parser.add_argument("--out", type=Path, default=Path("dist"))
    parser.add_argument("--runtime-dir", type=Path, help="directory containing CK2.dll and VxMath.dll")
    parser.add_argument("--verify-only", action="store_true")
    parser.add_argument("--vc6", action="store_true", help="use the Win32 NMAKE outputs")
    args = parser.parse_args()
    version = (ROOT / "VERSION").read_text().strip()
    require(re.fullmatch(r"\d+\.\d+\.\d+\.\d+", version), "invalid VERSION")
    runtime, os_name, arch = args.target.split("-")
    expected = dict(schemaVersion=1, hostId="player", version=version, runtime=runtime,
                    os=os_name, arch=arch, hostApi=dict(major=1, minor=0),
                    capabilities=dict(installationLock=1, startupBarrier=1, cleanup=1, normalExit=1))
    toolchain = "vc6" if args.vc6 else "msvc2022"
    artifact = args.out.resolve() / f"BallancePlayer-{version}-{toolchain}-x86.zip"
    sidecar = artifact.with_suffix(".zip.sha256")
    args.out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=artifact.parent) as folder:
        work = Path(folder)
        if args.vc6:
            stage = ROOT
            fixture = ROOT / "Release/Player/Vc6HostTest.exe"
        else:
            build = args.build.resolve()
            stage = work / "stage"
            subprocess.run(["cmake", "--install", build, "--prefix", stage,
                            "--config", "Release", "--component", "Runtime"], check=True)
            fixture = build / "tests/Release/HostApiTest.exe"
        for name in ("Player.exe", "ConfigTool.exe"):
            with pefile.PE(str(stage / "Bin" / name), fast_load=True) as pe:
                linker = pe.OPTIONAL_HEADER
                valid = (linker.MajorLinkerVersion == 6 if args.vc6 else
                         linker.MajorLinkerVersion == 14 and linker.MinorLinkerVersion >= 30)
                require(valid, f"expected {toolchain} build: {name}")
        engine = resolve_runtime(args.runtime_dir)
        files = {name: stage / "Bin" / name
                 for name in ("Player.exe", "ConfigTool.exe")}
        for name in ("README.md", "README_zh-CN.md", "LICENSE"):
            files[name] = ROOT / name
        files = {f"{artifact.stem}/{name}": source for name, source in files.items()}
        header = ROOT / "include/BallancePlayer/HostApi.h"
        attachment = artifact.parent / header.name
        if args.verify_only:
            require(sidecar.read_text(encoding="ascii") == checksum(artifact), "checksum mismatch")
            require(attachment.is_file() and attachment.read_bytes() == header.read_bytes(),
                    "missing or stale HostApi.h attachment")
            candidate = artifact
        else:
            candidate = work / artifact.name
            with zipfile.ZipFile(candidate, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as package:
                for name, source in sorted(files.items()):
                    package.write(source, name)
        verify_zip(candidate, files, expected, work / "extracted")
        actual = verify_runtime(work / "extracted" / artifact.stem, engine, fixture, work)
        require(same_descriptor(actual, expected), "HostApiTest returned incompatible capabilities")
        if not args.verify_only:
            digest = work / sidecar.name
            digest.write_bytes(checksum(candidate).encode("ascii"))
            shutil.copyfile(header, work / header.name)
            (work / header.name).replace(attachment)
            candidate.replace(artifact)
            digest.replace(sidecar)
    print("Verified", checksum(artifact).strip())


if __name__ == "__main__":
    main()
