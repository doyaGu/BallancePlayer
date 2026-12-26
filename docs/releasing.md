# Standalone Windows release

Run from a clean `main` checkout. This repository publishes one Windows x86 package for the original game. Ballanced distributes its own Player component separately.

Use the build prerequisites in the README, Windows PowerShell, Python 3.9+ with `pefile`, and the game's matching 32-bit engine directory. Keep `CK2.dll`, `VxMath.dll` and their dependencies there. The verifier uses them locally. Set `VC6_ROOT` for the default release build.

1. Update the four-part `VERSION`, both changelogs and `docs/releases/v<version>.md`. A zero fourth component is omitted from the tag and notes filename. For example, `0.4.0.0` uses `v0.4.0`.
2. Set `$engine` to the game's 32-bit runtime directory, for example `$engine = 'C:\Games\Ballance\Bin'`.
3. Build with NMAKE, run the native tests and verify the candidate offline. The second command rechecks the same archive. Neither command requires CMake.

   ```powershell
   .\scripts\release.bat -PrepareOnly -RuntimeDir $engine
   .\scripts\release.bat -PrepareOnly -SkipPackage -RuntimeDir $engine
   ```

   Review the generated notes and checksum in `dist/`. The only attachments are `BallancePlayer-<VERSION>-virtools-windows-x86.zip` and its `.zip.sha256` file. Keep the exact build outputs and source files for the second check. `-SkipBuild` repackages existing binaries. For an independent comparison, use `release-msvc2022.bat` with a separate `-OutputDir` since the package name is the same.

4. For an approved release, verify the remote tag points at the tested commit. Use the second command without `-PrepareOnly` to create the release with GitHub CLI. Add `-Draft` or `-Prerelease` as needed. An existing release is never overwritten by default. `-ReplaceAssets` explicitly replaces the two assets only. Update the published notes separately if the digest changes.

## Full regression suite

The separate MSVC 2022 test build uses CMake and GoogleTest. Run these checks before publishing. They can run on a different machine from the release build.

```powershell
$env:Path = "$engine;$env:Path"
cmake -S . -B build-check -G "Visual Studio 17 2022" -A Win32 -DPLAYER_TEST_PACKAGE=ON "-DPLAYER_TEST_WIN_RUNTIME=$engine"
cmake --build build-check --config Release
ctest --test-dir build-check -C Release --output-on-failure
```
