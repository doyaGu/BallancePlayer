"""Run one HostApiTest against itself, or pass another target as the peer."""
import ctypes
import json
import os
from pathlib import Path
import string
import subprocess
import sys
import tempfile
import time


def worker(exe, directory, mode):
    args = [exe]
    if Path(exe).name != "Vc6HostTest.exe":
        args.extend(["--gtest_also_run_disabled_tests", "--gtest_filter=HostApiTest.DISABLED_Process"])
    return subprocess.Popen(
        args,
        env=dict(os.environ, BP_CASE=mode, BP_SANDBOX=str(directory)),
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)


def finish(child, data=None):
    try:
        log = child.communicate(data, timeout=15)[0]
    except subprocess.TimeoutExpired:
        child.kill()
        child.communicate()
        raise
    gtest = Path(child.args[0]).name != "Vc6HostTest.exe"
    if child.returncode or (gtest and b"[       OK ] HostApiTest.DISABLED_Process" not in log):
        raise RuntimeError(f"host worker exited {child.returncode}: " + log.decode(errors="replace"))


def capture(exe, directory):
    (directory / "A").mkdir(exist_ok=True)
    finish(worker(exe, directory, "metadata"))
    host = json.loads((directory / "host.json").read_bytes())
    if (directory / "version").read_text().splitlines() != [host["version"]] * 2:
        raise ValueError("GetHostInfo version differs from GetCapabilities")
    return host


def check(host, peer):
    drives = ctypes.windll.kernel32.GetLogicalDrives()
    missing = next((c for i, c in reversed(list(enumerate(string.ascii_uppercase)))
                    if not drives & (1 << i)), None)
    if missing:
        finish(worker(host, Path(missing + ":/"), "absent"))
    with tempfile.TemporaryDirectory() as tmp:
        base = Path(tmp)
        print(capture(host, base))
        (base / "B").mkdir()
        ready = base / "ready"

        def run(mode):
            finish(worker(peer, base, mode))

        # A Loader can create ModLoader while a different installation
        # uses its Plugins subdirectory. Neither component may become writable.
        parent = base / "A" / "ModLoader"
        for holder, probe in [("parent", "nested"), ("parent", "alias-blocked"),
                              ("reader", "check"), ("writer", "busy"),
                              ("normal", "free"), ("quarantine", "check")]:
            ready.unlink(missing_ok=True)
            # VC6 implements only the shared Player lease. Exercise it against
            # the modern installer writer in both directions.
            writer = holder == "writer" and Path(host).name == "Vc6HostTest.exe"
            child = worker(peer if writer else host, base, holder)
            try:
                deadline = time.monotonic() + 15
                while not ready.exists():
                    if child.poll() is not None or time.monotonic() > deadline:
                        raise RuntimeError(f"{holder} failed to acquire lease")
                    time.sleep(.02)
                finish(worker(host if writer else peer, base, probe))
                if holder == "parent" and probe == "nested":
                    parent.mkdir()
                    run(probe)
                    if (parent / "Plugins").exists() or (parent / "Mods").exists():
                        raise RuntimeError("writer created a component while leased")
                    component = parent / "Plugins"
                    component.mkdir()
                    run(probe)
                    alias = base / "linked"
                    subprocess.run(["powershell.exe", "-NoProfile", "-Command",
                                    "New-Item -ItemType Junction -Path linked "
                                    "-Target (Resolve-Path A/ModLoader/Plugins).Path | Out-Null"],
                                   cwd=base, check=True, timeout=15)
                    assert alias.samefile(component)
                    run("alias-blocked")
                if holder == "reader" and (base / "shared").exists():
                    raise RuntimeError("blocked writer created a shared directory")
            finally:
                finish(child, b"x")
            if holder == "parent":
                run("alias-free")
                run("released")
            else:
                run("free")
        run("interrupt")
        finish(worker(host, base, "pending"))


if __name__ == "__main__":
    check(sys.argv[1], sys.argv[-1])
