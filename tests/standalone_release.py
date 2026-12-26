"""Exercise the standalone release script offline, including its gh arguments."""
import argparse
import hashlib
import json
import re
from pathlib import Path
import subprocess
import tempfile
import zipfile


# A PowerShell function shadows the executable. No credentials or network required.
HARNESS = r"""
param($Root, $Build, $OutputDir, $Mode, $Toolchain, $Runtime)
$ErrorActionPreference = "Stop"
function global:gh {
    if ($Mode -in "prepare", "package") { throw "Unexpected gh call" }
    $record = ConvertTo-Json -InputObject @($args) -Compress
    Add-Content -LiteralPath "$OutputDir\calls.jsonl" -Value $record -Encoding UTF8
    $global:LASTEXITCODE = 0
}
$options = @{
    OutputDir = $OutputDir
    MsvcBuildDir = $Build
}
if ($Toolchain -ne "All") { $options.Toolchain = $Toolchain }
if ($Runtime) {
    if ($Mode -eq "package") { $options.Win32RuntimeDir = $Runtime }
    else { $options.RuntimeDir = $Runtime }
}
if ($Mode -eq "package") { $options.SkipBuild = $true }
else { $options.SkipPackage = $true }
if ($Mode -eq "create") {
    $options.Draft = $true
    $options.Prerelease = $true
} elseif ($Mode -eq "replace") {
    $options.ReplaceAssets = $true
} else {
    $options.PrepareOnly = $true
}
& "$Root\scripts\release.ps1" @options
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build")
    parser.add_argument("--runtime-dir")
    parser.add_argument("--both", action="store_true", help="also exercise the default release with NMAKE outputs")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    version = (root / "VERSION").read_text().strip()
    release = version.removesuffix(".0")
    tag = f"v{release}"
    with tempfile.TemporaryDirectory(prefix="Player release ") as directory:
        output = Path(directory)
        harness = output / "offline.ps1"
        harness.write_text(HARNESS, encoding="ascii")
        calls = output / "calls.jsonl"
        packages = {"msvc2022": "MSVC 2022"}
        if args.both:
            packages = {"vc6": "Visual C++ 6.0", **packages}
        archives = [output / f"BallancePlayer-{version}-{key}-x86.zip" for key in packages]
        notes = output / f"BallancePlayer-{version}-release-notes.md"

        def run(mode, reject=None):
            command = ["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass",
                       "-File", harness, root, args.build, output, mode, "All" if args.both else "MSVC2022"]
            if args.runtime_dir:
                command.append(args.runtime_dir)
            result = subprocess.run(command, cwd=output, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, timeout=60)
            if (result.returncode != 0) != bool(reject) or (reject and reject not in result.stdout):
                raise RuntimeError(result.stdout.decode(errors="replace"))

        run("package")
        originals = {path: path.read_bytes() for path in archives}
        header = output / "HostApi.h"
        original_header = (root / "include/BallancePlayer/HostApi.h").read_bytes()
        if header.read_bytes() != original_header:
            raise AssertionError("incorrect standalone header")
        for archive in archives:
            expected = ["Player.exe", "ConfigTool.exe", "README.md", "README_zh-CN.md", "LICENSE"]
            with zipfile.ZipFile(archive) as package:
                if sorted(package.namelist()) != sorted(f"{archive.stem}/{name}" for name in expected):
                    raise AssertionError(package.namelist())
        run("prepare")
        if calls.exists() or any(path.read_bytes() != data for path, data in originals.items()):
            raise AssertionError("offline verification published or rebuilt assets")
        intro = (root / f"docs/releases/{tag}.md").read_text(encoding="utf-8").rstrip()
        text = notes.read_text(encoding="utf-8-sig")
        changelog = (root / "README.md").read_text(encoding="utf-8")
        if not re.fullmatch(rf"# {re.escape(tag)} \(\d{{4}}-\d{{2}}-\d{{2}}\)", intro.splitlines()[0]):
            raise AssertionError("expected a dated version heading")
        if "\n##" + intro + "\n" not in changelog:
            raise AssertionError("release notes differ from the dated changelog")
        if not (text.startswith(intro)
                and "Attached packages:" in text
                and "Each package contains:" in text and "HostApi.h" in intro
                and "HostApi.h" not in text.split("Each package contains:")[1]
                and "SHA256 checksum files" in text and "SDL" not in text.upper()
                and text.count(".zip:") == len(archives)):
            raise AssertionError(text)

        for suffix in ("sdl-windows-x64", "virtools-windows-x86"):
            (output / f"BallancePlayer-{version}-{suffix}.zip").write_bytes(b"old")
        assets = []
        for archive, label in zip(archives, packages.values()):
            if f"- {archive.name}: {label} x86 build" not in text:
                raise AssertionError(text)
            sidecar = archive.with_suffix(".zip.sha256")
            assets.extend([str(archive), str(sidecar)])
            digest = hashlib.sha256(originals[archive]).hexdigest()
            expected = f"{digest}  {archive.name}\n".encode("ascii")
            if sidecar.read_bytes() != expected:
                raise AssertionError("incorrect SHA-256 file")
            sidecar.write_bytes(b"invalid")
            run("create", reject=b"checksum mismatch")
            sidecar.write_bytes(expected)
            archive.unlink()
            run("create", reject=b"FileNotFoundError")
            archive.write_bytes(originals[archive])
        if args.both:
            # A valid checksum for the other toolchain must not allow a mislabeled build.
            archive.write_bytes(originals[archives[0]])
            digest = hashlib.sha256(archive.read_bytes()).hexdigest()
            sidecar.write_bytes(f"{digest}  {archive.name}\n".encode("ascii"))
            run("create", reject=b"missing, duplicate")
            archive.write_bytes(originals[archive])
            sidecar.write_bytes(expected)
        assets.append(str(header))
        header.unlink()
        run("create", reject=b"missing or stale HostApi.h")
        header.write_bytes(b"stale")
        run("create", reject=b"missing or stale HostApi.h")
        header.write_bytes(original_header)
        if calls.exists():
            raise AssertionError("invalid assets reached gh")
        run("create")
        run("replace")
        commands = [json.loads(line) for line in calls.read_text(encoding="utf-8-sig").splitlines()]
        if commands != [
            ["release", "create", tag, *assets, "--title", tag,
             "--notes-file", str(notes), "--draft", "--prerelease"],
            ["release", "upload", tag, *assets, "--clobber"],
        ]:
            raise AssertionError(commands)


if __name__ == "__main__":
    main()
