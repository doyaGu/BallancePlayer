"""Exercise the standalone release script offline, including its gh arguments."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


# A PowerShell function shadows the executable. No credentials or network required.
HARNESS = r"""
param($Root, $Build, $OutputDir, $Mode, $Runtime)
$ErrorActionPreference = "Stop"
function global:gh {
    if ($Mode -in "prepare", "package") { throw "Unexpected gh call" }
    $record = ConvertTo-Json -InputObject @($args) -Compress
    Add-Content -LiteralPath "$OutputDir\calls.jsonl" -Value $record -Encoding UTF8
    $global:LASTEXITCODE = 0
}
$options = @{
    Toolchain = "MSVC2022"
    OutputDir = $OutputDir
    MsvcBuildDir = $Build
}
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
        archive = output / f"BallancePlayer-{version}-virtools-windows-x86.zip"
        sidecar = archive.with_suffix(".zip.sha256")
        notes = output / f"BallancePlayer-{version}-release-notes.md"

        def run(mode, reject=None):
            command = ["powershell.exe", "-NoProfile", "-ExecutionPolicy", "Bypass",
                       "-File", harness, root, args.build, output, mode]
            if args.runtime_dir:
                command.append(args.runtime_dir)
            result = subprocess.run(command, cwd=output, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, timeout=60)
            if (result.returncode != 0) != bool(reject) or (reject and reject not in result.stdout):
                raise RuntimeError(result.stdout.decode(errors="replace"))

        run("package")
        original = archive.read_bytes()
        digest = hashlib.sha256(original).hexdigest()
        expected = f"{digest}  {archive.name}\n".encode("ascii")
        if sidecar.read_bytes() != expected:
            raise AssertionError("incorrect SHA-256 file")
        run("prepare")
        if calls.exists() or archive.read_bytes() != original:
            raise AssertionError("offline verification published or rebuilt assets")
        intro = (root / f"docs/releases/{tag}.md").read_text(encoding="utf-8").rstrip()
        text = notes.read_text(encoding="utf-8-sig")
        if not text.startswith(intro) or digest not in text or archive.name not in text or "SDL" in text.upper():
            raise AssertionError(text)

        # Pre-existing unrelated packages must never enter the release.
        (output / f"BallancePlayer-{version}-sdl-windows-x64.zip").write_bytes(b"old")
        sidecar.write_bytes(b"invalid")
        run("create", reject=b"checksum mismatch")
        sidecar.write_bytes(expected)
        archive.unlink()
        run("create", reject=b"FileNotFoundError")
        if calls.exists():
            raise AssertionError("invalid assets reached gh")
        archive.write_bytes(original)
        run("create")
        run("replace")
        assets = [str(archive), str(sidecar)]
        commands = [json.loads(line) for line in calls.read_text(encoding="utf-8-sig").splitlines()]
        if commands != [
            ["release", "create", tag, *assets, "--title", f"BallancePlayer {release}",
             "--notes-file", str(notes), "--draft", "--prerelease"],
            ["release", "upload", tag, *assets, "--clobber"],
        ]:
            raise AssertionError(commands)


if __name__ == "__main__":
    main()
