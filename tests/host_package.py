"""Release-only test against the current CMake stage, never the user's dist directory."""
import hashlib
import os
import re
import shutil
import stat
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile


def snapshot(root):
    return {p.relative_to(root): p.read_bytes() if p.is_file() else None
            for p in root.rglob("*")}


def check_import_safety(package, case):
    with tempfile.TemporaryDirectory() as directory:
        base = Path(directory)
        source = base / "original \u6e38\u620f\U0001f3ae"
        target = base / "portable"
        if case in ("nested", "junction"):
            source = target / "Textures/original-copy"
        elif case == "reverse":
            target = source / "Sounds/portable"
        elif case == "sibling":
            source = target / "Textures-backup"
        package.extractall(target)

        def write(path, data):
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)

        for root, data in ((source, b"new"), (target, b"old")):
            for name in ("base.cmo", "Database.tdb", "Textures/t", "Sounds/s", "Text/m", "3D Entities/b"):
                write(root / name, data)
        write(source / "keep.txt", b"original")
        argument = source
        if case == "junction":
            argument = base / "linked"
            subprocess.run(["powershell.exe", "-NoProfile", "-Command",
                            "New-Item -ItemType Junction -Path linked "
                            "-Target (Resolve-Path portable/Textures/original-copy).Path -ErrorAction Stop | Out-Null"],
                           cwd=base, check=True, timeout=15)
        if case.startswith(("source:", "target:")):
            side, item = case.split(":")
            path = (source if side == "source" else target) / item
            if path.is_dir():
                shutil.rmtree(path)
                write(path, b"unexpected file")
            else:
                if path.exists():
                    path.unlink()
                write(path / "keep.txt", b"unexpected directory")
        readonly = ("Sounds/s", "Database.tdb", "base.cmo")
        if case in ("readonly", "retry"):
            for name in readonly:
                (source / name).chmod(stat.S_IREAD)
        if case == "protected":
            (target / "Textures/t").chmod(stat.S_IREAD)

        def install(expected):
            proc = subprocess.run([target / "Bin/Installer.exe", argument], cwd=base,
                                  capture_output=True, timeout=20)
            if proc.returncode != expected:
                raise AssertionError((case, proc.returncode, proc.stderr))
            if (target / ".ballance-import").exists():
                raise AssertionError(f"{case}: staging not cleared")

        before = snapshot(base)
        if case == "retry":
            with (target / "base.cmo").open("rb"):
                install(1)
            if snapshot(base) != before:
                raise AssertionError("rollback changed installed data")
        if case in ("readonly", "retry", "sibling"):
            original = snapshot(source)
            install(0)
            install(0)
            if snapshot(source) != original or (target / "Sounds/s").read_bytes() != b"new":
                raise AssertionError(f"{case}: source changed or import failed")
            if case != "sibling":
                for name in readonly:
                    if not (source / name).stat().st_file_attributes & stat.FILE_ATTRIBUTE_READONLY:
                        raise AssertionError(f"{case}: source attribute changed")
                    if (target / name).stat().st_file_attributes & stat.FILE_ATTRIBUTE_READONLY:
                        raise AssertionError(f"{case}: inherited read-only attribute")
        else:
            install(1)
            if snapshot(base) != before:
                raise AssertionError(f"{case}: failed import modified data")
            if case == "protected" and not (target / "Textures/t").stat().st_file_attributes & stat.FILE_ATTRIBUTE_READONLY:
                raise AssertionError("changed protected destination attributes")


IMPORT_CASES = ("nested", "junction", "reverse", "sibling", "readonly", "retry", "protected",
                "source:Textures", "source:base.cmo", "source:Database.tdb", "target:Sounds",
                "target:base.cmo", "target:Database.tdb", "target:Database.tdb.original")


def check_installer(package):
    for case in IMPORT_CASES:
        check_import_safety(package, case)

    with tempfile.TemporaryDirectory() as directory:
        source = Path(directory) / "source"
        target = Path(directory) / "\u6e38\u620f\U0001f3ae"
        package.extractall(target)
        items = ("3D Entities/fixture", "Sounds/fixture", "Text/fixture",
                 "Textures/a-first.bmp", "Textures/z-held.bmp", "base.cmo", "Database.tdb")
        for name in items:
            for root, data in ((source, b"new"), (target, b"old")):
                if root == target and name.startswith("3D Entities/"):
                    continue  # Rollback must also undo a newly installed directory.
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
        (target / "Textures/old-only.bmp").write_bytes(b"old texture")
        (target / "Database.tdb.original").write_bytes(b"original")
        (target / "keep.txt").write_bytes(b"untouched")

        def install(expected, case):
            proc = subprocess.run([target / "Bin/Installer.exe", source], cwd=target,
                                  capture_output=True, timeout=20)
            if proc.returncode != expected:
                raise AssertionError((case, proc.returncode, proc.stderr))

        before = snapshot(target)
        if sys.platform == "win32":
            for name in ("base.cmo", "Textures/z-held.bmp", "Database.tdb", "Database.tdb.original"):
                with (target / name).open("rb"):
                    install(1, name)
                if snapshot(target) != before:
                    raise AssertionError(f"partial installation after failure at {name}")

        staging = target / ".ballance-import"
        staging.mkdir()
        (staging / "pending").write_bytes(b"keep")
        pending = snapshot(target)
        install(1, "existing staging")
        if snapshot(target) != pending:
            raise AssertionError("existing staging changed")
        (staging / "pending").unlink()
        staging.rmdir()

        install(0, "UTF-8 upgrade")
        for name in (*items, "Database.tdb.original"):
            if (target / name).read_bytes() != b"new":
                raise AssertionError(name)
        if staging.exists() or (target / "Textures/old-only.bmp").exists():
            raise AssertionError("upgrade did not clean up")
        if (target / "keep.txt").read_bytes() != b"untouched":
            raise AssertionError("unrelated data changed")

        (source / "base.cmo").unlink()
        (source / "Database.tdb").write_bytes(b"update")
        install(0, "partial source with existing base.cmo")
        if (target / "base.cmo").read_bytes() != b"new" or (target / "Database.tdb").read_bytes() != b"update":
            raise AssertionError("partial import lost existing data")

        (target / "base.cmo").unlink()
        (source / "Database.tdb").write_bytes(b"unusable")
        before = snapshot(target)
        install(1, "missing base.cmo in both locations")
        if snapshot(target) != before:
            raise AssertionError("failed final validation left a partial installation")


def check_player_arguments(package):
    # Use the same engine pair as the packaging command. An invalid rasterizer
    # exits after config initialization and before creating a window or starting CK.
    runtime = next(Path(d) for d in os.get_exec_path() if d and (Path(d) / "CK2.dll").is_file())
    with tempfile.TemporaryDirectory() as directory:
        base = Path(directory)
        root = base / "Game \u6e38\u620f\U0001f3ae"
        package.extractall(root)
        binary = root / "Bin"
        for name in ("CK2.dll", "VxMath.dll"):
            shutil.copyfile(runtime / name, binary / name)
        ini = binary / "Player.ini"
        ini.unlink()
        cases = (None, "ascii.ini", "\u8bbe\u7f6e.ini", "\u8bbe\u7f6e \U0001f3ae.ini",
                 base / "\u914d\u7f6e" / "custom.ini")
        for path in cases:
            expected = ini if path is None else binary / path
            expected.parent.mkdir(exist_ok=True)
            args = [binary / "Player.exe", "--root-path", root, "--log", root / "\u65e5\u5fd7.log"]
            if path is not None:
                args.extend(["--config", path])
            proc = subprocess.run([*args, "--rasterizer", "invalid"], cwd=base,
                                  capture_output=True, timeout=15)
            if proc.returncode != 2 or not expected.is_file() or b"[Graphics]" not in expected.read_bytes():
                raise AssertionError((path, proc.returncode, proc.stderr))
            expected.unlink()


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
        if target == "sdl-windows-x64":
            with zipfile.ZipFile(artifact) as package:
                check_installer(package)
                check_player_arguments(package)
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
