# Standalone Windows release

Run from a clean `main` checkout. This repository publishes two Windows x86 builds for the original game. Ballanced distributes its own Player component separately.

Use the build prerequisites in the README, Windows PowerShell, Python 3.9+ with `pefile`, and the game's matching 32-bit engine directory. Keep `CK2.dll`, `VxMath.dll` and their dependencies there. The verifier uses them locally. Set `VC6_ROOT` for NMAKE and install MSVC 2022 and CMake for the second build.

1. Update the four-part `VERSION`, both changelogs and `docs/releases/v<version>.md`. A zero fourth component is omitted from the tag and notes filename. For example, `0.4.0.0` uses `v0.4.0`. Use the tag alone as the release title. Start the notes with `# v0.4.0 (2026-12-26)` and follow the changelog sections for that version.
2. Set `$engine` to the game's 32-bit runtime directory, for example `$engine = 'C:\Games\Ballance\Bin'`.
3. Build both packages and verify them offline. The second command rechecks the same archives.

   ```powershell
   .\scripts\release.bat -PrepareOnly -RuntimeDir $engine
   .\scripts\release.bat -PrepareOnly -SkipPackage -RuntimeDir $engine
   ```

   Review the dated release notes in `dist/` and check the five attachments. Each ZIP contains a single folder named after the archive, with both executables, both READMEs and the license directly inside.

   - `BallancePlayer-<VERSION>-vc6-x86.zip` and `.zip.sha256`
   - `BallancePlayer-<VERSION>-msvc2022-x86.zip` and `.zip.sha256`
   - `HostApi.h` shared by both builds, copied from `include/BallancePlayer/HostApi.h`

   Keep the exact build outputs and source files for verification. Use `-SkipBuild` to repackage existing binaries. To prepare a single build, use `release-vc6.bat` (no CMake required) or `release-msvc2022.bat` with `-PrepareOnly`. Run the default verification again to generate the combined notes before publishing both.

4. For an approved release, verify the remote tag points at the tested commit. Use the second command without `-PrepareOnly` to create the release with GitHub CLI. Add `-Draft` or `-Prerelease` as needed. An existing release is never overwritten by default. `-ReplaceAssets` explicitly replaces the selected packages, checksums and shared header. Update the published notes separately if the package list changes.

## Full regression suite

The separate MSVC 2022 test build uses CMake and GoogleTest. Run these checks before publishing. They can run on a different machine from the release build.

```powershell
$env:Path = "$engine;$env:Path"
cmake -S . -B build-check -G "Visual Studio 17 2022" -A Win32 -DPLAYER_TEST_PACKAGE=ON "-DPLAYER_TEST_WIN_RUNTIME=$engine"
cmake --build build-check --config Release
ctest --test-dir build-check -C Release --output-on-failure
```

With both builds available, run `python tests/standalone_release.py build-check --runtime-dir $engine --both` to exercise the full attachment list and rejection of mismatched archives without contacting GitHub.
