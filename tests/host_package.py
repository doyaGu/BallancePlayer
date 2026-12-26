"""Release-only test against the current CMake stage, never the user's dist directory."""
import hashlib
import re
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile


def check(target, build):
    root = Path(__file__).resolve().parents[1]
    # Test fixtures can use the standard filesystem. Player and its SDK cannot.
    forbidden = re.compile(rb"#\s*include\s*[<\"](?:experimental/)?filesystem[>\"]|std\s*::\s*(?:experimental\s*::\s*)?filesystem\b")
    for folder in (root / "src", root / "include"):
        for path in folder.rglob("*"):
            if path.suffix in {".cpp", ".h", ".hpp", ".inl", ".cc"} and forbidden.search(path.read_bytes()):
                raise AssertionError(f"unsupported filesystem dependency in {path}")
    tool = root / "tools/player_package.py"
    with tempfile.TemporaryDirectory() as directory:
        command = [sys.executable, tool, target, "--build", build, "--out", directory]
        subprocess.run(command, check=True)
        command.append("--verify-only")
        subprocess.run(command, check=True)
        artifact, = Path(directory).glob("*.zip")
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
                    (Path(runtime) / dll).write_bytes(package.read("Bin/Player.exe"))
            reject("missing import")
            del command[-2:]

        sidecar.write_text("incorrect", encoding="ascii")
        reject("checksum mismatch")
        companion = "Bin/SDL3.dll" if target.startswith("sdl-") else "Bin/ConfigTool.exe"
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
