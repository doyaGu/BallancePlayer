"""Release-only test against the current CMake stage, never the user's dist directory."""
import hashlib
import os
import re
import shutil
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile


def check(build, *options):
    root = Path(__file__).resolve().parents[1]
    # Test fixtures can use the standard filesystem. Player and its SDK cannot.
    forbidden = re.compile(rb"#\s*include\s*[<\"](?:experimental/)?filesystem[>\"]|std\s*::\s*(?:experimental\s*::\s*)?filesystem\b")
    for folder in (root / "src", root / "include"):
        for path in folder.rglob("*"):
            if path.suffix in {".cpp", ".h", ".hpp", ".inl", ".cc"} and forbidden.search(path.read_bytes()):
                raise AssertionError(f"unsupported filesystem dependency in {path}")
    tool = root / "tools/player_package.py"
    with tempfile.TemporaryDirectory() as directory:
        command = [sys.executable, tool, "--build", build, "--out", directory, *options]
        subprocess.run(command, check=True)
        command.append("--verify-only")
        subprocess.run(command, check=True)
        artifact, = Path(directory).glob("*.zip")
        version = (root / "VERSION").read_text().strip()
        if artifact.name != f"BallancePlayer-{version}-msvc2022-x86.zip":
            raise AssertionError(artifact.name)
        with zipfile.ZipFile(artifact) as package:
            expected = ["Player.exe", "ConfigTool.exe",
                        "README.md", "README_zh-CN.md", "LICENSE"]
            if sorted(package.namelist()) != sorted(f"{artifact.stem}/{name}" for name in expected):
                raise AssertionError(package.namelist())
        sidecar = artifact.with_suffix(".zip.sha256")

        def reject(reason):
            result = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            if result.returncode == 0 or reason.encode() not in result.stdout:
                raise RuntimeError(result.stdout.decode(errors="replace"))

        # An architecture match alone is insufficient. A same-machine PE
        # without the required engine exports must fail before the probe runs.
        with tempfile.TemporaryDirectory() as runtime:
            command.extend(["--runtime-dir", runtime])
            reject("missing runtime")
            with zipfile.ZipFile(artifact) as package:
                for dll in ("CK2.dll", "VxMath.dll"):
                    (Path(runtime) / dll).write_bytes(package.read(f"{artifact.stem}/Player.exe"))
            reject("missing import")
            del command[-2:]

        # A 64-bit system image can stand in for a wrong-machine engine.
        # Only copy into a fresh test directory. No second game installation is needed.
        if sys.maxsize > 2**32:
            with tempfile.TemporaryDirectory() as fake_engine:
                for name in ("CK2.dll", "VxMath.dll"):
                    shutil.copyfile(Path(os.environ["SystemRoot"]) / "System32/kernel32.dll",
                                    Path(fake_engine) / name)
                command.extend(["--runtime-dir", fake_engine])
                reject("wrong architecture")
                del command[-2:]

        sidecar.write_text("incorrect", encoding="ascii")
        reject("checksum mismatch")
        companion = f"{artifact.stem}/ConfigTool.exe"
        with zipfile.ZipFile(artifact) as package:
            files = {name: package.read(name) for name in package.namelist()}
        for omit, reason in [(companion, "missing, duplicate"), (None, "archive differs")]:
            with zipfile.ZipFile(artifact, "w") as package:
                for name, data in files.items():
                    if name != omit:
                        package.writestr(name, data if name != companion else b"stale")
            digest = hashlib.sha256(artifact.read_bytes()).hexdigest()
            sidecar.write_bytes(f"{digest}  {artifact.name}\n".encode("ascii"))
            reject(reason)


if __name__ == "__main__":
    check(*sys.argv[1:])
