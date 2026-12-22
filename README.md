# BallancePlayer

## Overview

BallancePlayer is a modern, enhanced player for the game Ballance, developed by decompiling and improving the original version. It offers various new features and optimizations to deliver an improved gaming experience while maintaining compatibility with the original game.

The cross-platform SDL3 instructions in this document describe the `sdl` branch.

## Features

- Portable and ready to use, no configuration needed to start the game
- Support for `.ini` file configurations
- Built-in configuration dialog for first-time setup and in-game changes
- Command-line options for flexibility
- 32-bit color mode support
- Compatibility with monitors that don't support 640x480 resolution
- High refresh rate monitor support
- In-game resolution switching support
- Hotkeys for toggling fullscreen mode and closing the game
- No registry modifications
- Built-in replacements for the legacy `Dsetup.dll` and `ResDll.dll` launcher functionality
- Fixes for bugs present in the original player
- Various performance improvements

## System Requirements

BallancePlayer is continuously built as part of the Ballanced runtime for:

| Platform | Architectures |
|----------|---------------|
| Windows | x86, x64, ARM64 |
| Linux | x64, ARM64 |
| macOS | x64, ARM64 |

The exact minimum OS version depends on the SDL3 package and compiler used for a release. The Ballanced root `CMakePresets.json` is the source of truth for the supported full-runtime matrix.

## Installation

Players install BallancePlayer with a [Ballanced release](https://github.com/doyaGu/Ballanced/blob/sdl/README.md#installation): its setups and packages carry the complete runtime, and Ballance Installer copies the data of the original game. The player finds the game in one of two layouts.

### `Bin` layout

The player runs from `Bin/`, and the game root is the folder above it: `base.cmo`, `Database.tdb`, `3D Entities`, `Sounds`, `Text`, and `Textures` sit there, next to `Bin/`. Ballanced's Windows and Linux packages use this layout. On macOS, `Ballance.app` reads the game data from `~/Library/Application Support/Ballance/Game`.

### Flat layout

You may also place `Player` (`Player.exe` on Windows), `base.cmo`, `Database.tdb`, asset folders, and all runtime modules in the same directory. When `base.cmo` is found next to the executable, the default root path becomes the executable directory.

## Building from Source

Player selects its `Ballance` user configuration namespace and
`BALLANCE_USER_CONFIG_HOME` environment override through NeMo2's configuration
profile API. TT game info retains the existing `Software\\Ballance\\Settings`
registry path. `Player.ini` and asset-relative saves keep their existing paths.

### Recommended: Ballanced superproject

Build through [Ballanced](https://github.com/doyaGu/Ballanced) for a complete, runnable runtime with pinned CK2, VxMath, renderer, manager, plugin, and Building Block revisions:

```bash
git clone --recurse-submodules https://github.com/doyaGu/Ballanced.git
cd Ballanced
cmake --preset windows-x86-runtime # choose the preset for your host
cmake --build --preset windows-x86-runtime-stage-release
ctest --preset windows-x86-runtime-stage-release
```

Release archives are created from that stage by the Ballanced superproject; BallancePlayer has no packaging of its own:

```bash
cmake -DSTAGE_ROOT=build/windows-x86-runtime/stage -DARCHIVE_PATH=dist/ballance-sdl-windows-x86-runtime.zip -P cmake/PackageStage.cmake
```

SDL3 must be discoverable by CMake. See the [Ballanced build guide](https://github.com/doyaGu/Ballanced/blob/sdl/BUILD.md) for Windows, Linux, and macOS presets.

### Standalone CMake build

BallancePlayer's checked-in presets currently cover Visual Studio 2022 on Windows x86 and x64:

```powershell
cmake --preset player-runtime-msvc-win32
cmake --build --preset player-runtime-win32-release
ctest --preset player-runtime-win32-release
```

Manual CMake builds can be used on other hosts. In a Ballanced source checkout, the sibling NeMo2 aggregator supplies the engine. The former sibling module layout is also supported. If CK2/VxMath are unavailable locally, set `VIRTOOLS_SDK_PATH` or enable `VIRTOOLS_SDK_FETCH_FROM_GIT`. Set `PLAYER_BUILDING_BLOCKS_INCLUDE_DIR` if the TT interface headers are outside either source layout. Standalone builds are for development and tests; they do not produce release packages.

## Hotkeys

- **[Alt] + [Enter]**: Switch between windowed and fullscreen mode.
- **[Alt] + [F4]**:  Force close the game.
- **[Alt] + [/]**:  Display an about box.
- **[Alt] + [C]**:  Open the configuration dialog. Changes saved during gameplay take effect after restarting the game.

## INI Settings

The `Player.ini` file contains several settings that control the behavior of the game. If `Player.ini` does not exist in the current directory, Player opens the configuration dialog on startup so you can create it before launching the game.

### Startup

- `LogMode`: Controls how logs are handled.
  - `0`: Append to the log file.
  - `1`: Overwrite the log file.
- `Verbose`: Toggles verbose logging.
  - `0`: Disabled.
  - `1`: Enabled.
- `ManualSetup`: Controls whether the setup dialog appears on startup.
  - `0`: Disabled.
  - `1`: Enabled.

### Graphics

- `Driver`: Specifies the driver ID of the graphics card to use.
- `BitsPerPixel`: Specifies color depth.
  - `32`: 32-bit color.
  - `16`: 16-bit color.
- `Width`: Specifies screen width (based on your monitor resolution).
- `Height`: Specifies screen height (based on your monitor resolution).
- `Widescreen` defaults to `0` and keeps the previous display behavior. Set it to `1` with `ApplyHotfix` enabled to preserve the vertical field of view, adapt menus, anchor the HUD and use full-width transitions. This also makes wide and high-resolution modes available in Graphics. Choose a supported width and height separately.
- `FullScreen`: Controls display mode.
  - `0`: Windowed mode.
  - `1`: Fullscreen mode.

### Window

- `ChildWindowRendering`: Controls whether rendering occurs in a child window.
  - `0`: Disabled.
  - `1`: Enabled.
- `Borderless`: Controls window borders.
  - `0`: Disabled.
  - `1`: Enabled.
- `ClipCursor`: Controls whether the cursor is clipped to the window.
  - `0`: Disabled.
  - `1`: Enabled.
- `AlwaysHandleInput`: Allows the player to handle input even when the window is in the background.
  - `0`: Disabled.
  - `1`: Enabled.
- `X`: Specifies the horizontal window coordinate (can be negative).
- `Y`: Specifies the vertical window coordinate (can be negative).

### Game

- `Language`: Sets the game language.
  - `0`: German.
  - `1`: English.
  - `2`: Spanish.
  - `3`: Italian.
  - `4`: French.
- `SkipOpening`: Controls whether to skip the opening animation.
  - `0`: Disabled.
  - `1`: Enabled.
- `ApplyHotfix`: Controls whether hotfixes are applied.
- `FixLifeHud`: Keeps the life bar aligned when gaining or losing a life. Enabled by default. Requires `ApplyHotfix`.
  - `0`: Disabled.
  - `1`: Enabled.
- `UnlockFramerate`: Unlocks the frame rate limitation.
  - `0`: Disabled.
  - `1`: Enabled.
- `UnlockWidescreen`: Unlocks non-4:3 resolutions.
  - `0`: Disabled.
  - `1`: Enabled.
- `UnlockHighResolution`: Unlocks resolutions higher than 1600x1200.
  - `0`: Disabled.
  - `1`: Enabled.
- `Debug`: Enables in-game debug mode.
  - `0`: Disabled.
  - `1`: Enabled.
- `Rookie`: Enables in-game rookie mode.
  - `0`: Disabled.
  - `1`: Enabled.

## Command-line Options

You can also use command-line options to customize game behavior:

```text
Player[.exe] [OPTIONS]
```
- `--verbose`: Enable verbose logging.
- `-m`, `--manual-setup`: Always show the setup dialog box at startup.
- `--rasterizer auto|sdlgpu|opengl|null` selects the graphics driver for this run. Dual builds default to `auto`, which tries SDL_GPU first and retries OpenGL once if the driver or graphics context is unavailable before game loading. Explicit names are strict. OpenGL requires desktop 3.3 Core or macOS 4.1 Core. Single-backend builds default to the compiled renderer. NULL is available for diagnostics. Legacy `Graphics.Driver` numbers retain their order with GL appended. The retired `bgfx` setting uses the compiled default. Choose either this option or `--video-driver`.
- `-v <driver>`, `--video-driver <driver>`: Set the graphics card driver ID.
- `-b <bpp>`, `--bpp <bpp>`: Set the bits per pixel (32 or 16).
- `-w <width>`, `--width <width>`: Set the screen width.
- `-h <height>`, `--height <height>`: Set the screen height.
- `-f`, `--fullscreen`: Start the game in fullscreen mode.
- Use `--widescreen` to enable the widescreen layout for this run.
- `-C`, `--child-window-rendering`: Enable child window rendering.
- `-c`, `--borderless`: Start the game in borderless mode.
- `--clip-cursor`: Clip the cursor to the window.
- `--always-handle-input`:  Allow input handling when the window is in the background.
- `-x <X>`, `--position-x <X>`: Set the window's X coordinate.
- `-y <Y>`, `--position-y <Y>`: Set the window's Y coordinate.
- `-l <lang>`, `--lang <lang>`: Set the game language.
- `--skip-opening`: Skip the opening animation.
- `--disable-hotfix`: Disable script hotfixes.
- `--disable-life-hud-fix`: Disable the life bar position fix.
- `-u`, `--unlock-framerate`: Unlock the frame rate limitation.
- `--unlock-widescreen`: Unlock non-4:3 resolutions.
- `--unlock-high-resolution`: Unlock resolutions higher than 1600x1200.
- `-d`, `--debug`: Enable in-game debug mode.
- `-r`, `--rookie`: Enable in-game rookie mode.

### Path Options

- `--config <file>`: Use a specific `Player.ini` file.
- `--log <file>`: Write logs to a specific file.
- `--cmo <file>`: Load a specific composition file. This is a file path and does not change the resource root.
- `--root-path <dir>`: Set the resource root. Unless explicitly overridden, plugin, render engine, manager, building block, sound, bitmap, and data paths are derived from this root.
- `--plugin-path <dir>`: Set the plugin directory.
- `--render-engine-path <dir>`: Set the render engine directory.
- `--manager-path <dir>`: Set the manager directory.
- `--building-block-path <dir>`: Set the building block directory.
- `--sound-path <dir>`: Set the sound directory.
- `--bitmap-path <dir>`: Set the texture/bitmap directory.
- `--data-path <dir>`: Set the data directory used to resolve relative composition files such as `base.cmo`.

## Versioning

BallancePlayer is versioned independently from Ballanced and the engine/module repositories. The four-part value in `VERSION` is used for build metadata; release notes may omit a trailing `.0`. A Ballanced release pins an exact Player commit and has its own release tag.

## Contact

If you have any bugs or requests, please open an issue in this repository: [BallancePlayer](https://github.com/doyaGu/BallancePlayer).

## ChangeLog

### v0.3.9 (2026-09-24)

**New Features**

- Added a built-in configuration dialog.
- Added an in-game configuration entry through **[Alt] + [C]**. Saved changes take effect after restarting the game.
- Player now opens the configuration dialog on startup when `Player.ini` is missing.
- Added a standalone `ConfigTool.exe` with display-mode dropdowns and control tooltips.
- Added multi-monitor support and a startup prompt for an already-running Player instance.

**Bug Fixes**

- Fixed command-line option parsing so short options, long options, and option values are handled correctly.
- Fixed configuration default path handling so it always targets the same `Player.ini` used by Player.
- Preserved existing `Player.ini` settings when saving changes from the configuration dialog.
- Avoided saving temporary command-line overrides back into `Player.ini`.
- Recomputed related paths after root path overrides.
- Detected flat runtime layouts by using the executable directory as the default root when `base.cmo` is next to `Player.exe`.
- Clarified path handling so `--config`, `--log`, and `--cmo` remain file paths while `--root-path` controls resource directories.
- Preserved in-session configuration edits when opening the configuration dialog during gameplay.
- Report configuration save failures instead of silently ignoring them.
- Accepted shorthand 16-bit pixel formats such as `RGB565` and `ARGB1555`.
- Fixed fullscreen switching, screen-mode detection, and frame-rate unlocking.
- Fixed explicit configuration load/save paths and other runtime path handling.
- Fixed configuration tool tooltip lifetime issues and the VC6 Unicode instance prompt.
- Limited forced exit of an existing instance to the matching executable path.

**Changes**

- Improved VC6 and Virtools SDK build compatibility.
- Added release packaging support for VC6 and MSVC 2022 builds.
- Added version information to `ConfigTool.exe` and CMake build presets.

### v0.3.8 (2025-09-25)

**Bug Fixes**

- Fixed an issue where the window became invisible when switching from fullscreen to windowed mode.

### v0.3.7 (2025-09-24)

**New Features**

- Added support for external configuration file change detection and merging.

**Bug Fixes**

- Fixed an issue where plugin calls to ClipCursor could be disrupted when the ClipCursor setting was disabled.

### v0.3.6 (2025-08-20)

**Changes**

- Switched from ANSI to Unicode to improve compatibility and internationalization support.

### v0.3.5 (2025-05-23)

**New Features**

- Introduced a standalone configuration tool for easier management of game settings.
- Added support for loading custom game compositions.

**Bug Fixes**

- Fixed a crash that could occur when enabling verbose logging.

**Changes**

- Removed deprecated settings: `LoadAllManagers`, `LoadAllBuildingBlocks`, and `LoadAllPlugins`.
- The game no longer pauses by default when the window is deactivated.

### v0.3.4 (2025-04-24)

**New Features**

- Added support for DPI awareness handling to improve display scaling across different monitor configurations.

**Bug Fixes**

- Fixed an issue with the command line parser that could cause incorrect parameter handling.
- Resolved an irregular game acceleration issue that occurred when frequently switching between windowed and fullscreen modes.

**Changes**

- Removed the deprecated `PauseOnDeactivated` setting.
- Enhanced error handling with more descriptive messages and improved recovery from common failure states.

### v0.3.3 (2024-10-01)

**New Features**

- Added the `LogMode` setting to control log mode.
- Added the `Verbose` setting with the `--verbose` option to control debug log output.
- Introduced the `ApplyHotfix` setting with the `--no-hotfix` option to control whether script hotfixes are applied.
- Added the `ClipCursor` setting with the `--clip-cursor` option to manage cursor clipping behavior.
- Added more graphics settings and options.
- Improved error messaging for better clarity.

**Changes**

- Logs now overwrite the existing file instead of appending to it.
- Reorganized configuration categories for better structure.
- Where possible, relative paths are now used.

### v0.3.2 (2024-07-16)

**Bug Fixes**

- Fixed an issue with broken plugin registration.

**Changes**

- The application window now opens in the center of the screen by default.

### v0.3.1 (2024-03-04)

**Bug Fixes**

- Fixed a potential issue with abnormal resolution settings.

### v0.3.0 (2023-05-20)

**New Features**

- Added the `ChildWindowRendering` setting with the `--child-window-rendering` option to control rendering in a child window.

**Bug Fixes**

- Resolved a possible black screen issue when switching to full-screen mode.

**Changes**

- By default, rendering is no longer done in a separate window.

### v0.2.4 (2023-03-23)

**Bug Fixes**

- Fixed a game initialization failure that occurred when no screen mode was selected in the setup dialog.
- Corrected the render driver initialization process.

### v0.2.3 (2023-03-13)

**New Features**

- Added support for running multiple instances of the game.

**Bug Fixes**

- Fixed a crash that occurred when exiting the game.

**Changes**

- Deprecated the `Resizable` and `ClipMouse` settings.
- Enhanced error messages for better clarity.
- Refactored the codebase to simplify the implementation.

### v0.2.2 (2023-01-23)

**New Features**

- Added the `ManualSetup` setting and corresponding `--manual-setup` command-line option to control whether the setup dialog box is shown at startup.

**Bug Fixes**

- Fixed issues with short option parsing in the command line.

**Changes**

- Deprecated the `AdaptiveCamera` setting.
- Deprecated delay-loaded DLL.
- Deprecated path customization.
- Simplified the workaround for driver and screen mode enumeration.

### v0.2.1 (2022-11-24)

**New Features**

- Added support for console logging.
- Added the `LoadAllManagers` setting with the `--load-all-managers` command-line option to control whether all managers are loaded.
- Added the `LoadAllBuildingBlocks` setting with the `--load-all-building-blocks` option to control whether all building blocks are loaded.
- Added the `LoadAllPlugins` setting with the `--load-all-plugins` command-line option to control whether all plugins are loaded.

**Bug Fixes**

- Fixed an issue where the screen modes will be changed incorrectly.
- Resolved a startup failure caused by incorrect path settings.

**Changes**

- Removed the dependency on the modified version of `TT_InterfaceManager_RT.dll`.

### v0.2.0 (2022-10-15)

**New Features**

- Added a Chinese version of the README.

### v0.2.0-rc1 (2022-10-09)

**Bug Fixes**

- Fixed a potential crash issue that occurred upon exiting the game.

**Changes**

- Improved the game loop for better performance.

### v0.2.0-beta4 (2022-10-02)

**Bug Fixes**

- Fixed an issue preventing the player from switching between fullscreen and windowed mode when using OpenGL.
- Resolved problems with task switching that could lead to errors.

### v0.2.0-beta3 (2022-10-01)

**Bug Fixes**

- Fixed a UI crash that occurred during task switching in fullscreen mode.
- Resolved an issue where specifying a display driver had no effect.

**Changes**

- Swapped the positions of `Driver` and `Screen Mode` in the `FullScreen Setup` dialog.

### v0.2.0-beta2 (2022-09-28)

**Bug Fixes**

- Fixed a pop-up black screen issue after exiting.

### v0.2.0-beta1 (2022-09-28)

**Bug Fixes**

- Fixed forced fullscreen Vsync.
- Fixed the issue that window position can not be restored correctly.

### v0.2.0-alpha4 (2022-09-25)

**Bug Fixes**

- Resolved a black screen error on monitors that do not support 640x480 resolution.

### v0.2.0-alpha2 (2022-09-23)

**New Features**

- Added support for in-game debug mode.
- Introduced new command-line options like `--root-path=<dir>`.

### v0.2.0-alpha1 (2022-09-17)

**New Features**

- Added support for more resolutions, skipping the opening animation, mouse clipping, off-site startup, game path customization, and Virtools console output.
- Introduced many new settings and corresponding command-line options.

**Bug Fixes**

- Fixed issues with fullscreen setup.
- Resolved an issue where the player would get stuck when using custom resolutions.

**Changes**

- Unified log and error output.
- Rearranged settings and corresponding command-line options.

### v0.1.9 (2022-08-30)

**Bug Fixes**

- Fixed an issue with the position-saving mechanism when exiting fullscreen mode.

**Changes**

- If the window is resizable (with a title), it now appears in the upper-left corner with a slim margin from the screen edge when the window position is set to 0.
- The saved window position value can now be negative.
- The game will now save the last used game mode (fullscreen or windowed) and restore it the next time it starts up.

### v0.1.8 (2022-08-17)

**Bug Fixes**

- Fixed an issue where the game was locked at 60 FPS on 144Hz monitors when v-sync was enabled.
- Resolved a bug preventing the game from finding multiple display drivers.

### v0.1.7 (2022-08-15)

**New Features**

- Added `X` and `Y` settings with corresponding `-x` and `-y` options to set the screen coordinates of the upper-left corner of the window.

**Bug Fixes**

- Fixed an issue where the game window resized unnaturally before starting.

**Changes**

- The last window position is now saved and restored on the next startup.

### v0.1.6 (2022-08-05)

**New Features**

- Added the `Borderless` setting with the `-c` option to start in borderless mode.
- Added the `Resizable` setting with the `-s` option to make the window resizable.

**Changes**

- The window is now non-resizable by default.

### v0.1.5 (2022-07-20)

**New Features**

- Added support for 32-bit color mode.
- Added support for command-line long options.
- Added the `Language` setting with the `-l` option to set the game language.
- Added the `UnlockFramerate` setting with the `-u` option to unlock the frame-rate limit.

**Bug Fixes**

- Fixed a UI disorder bug during task switching.

**Changes**

- Changed the command-line option for disabling task switching from `-d` to `-e`.
- Reimplemented the initialization configuration mechanism.
- Rewrote command-line support.
- Integrated the functions of `ResDll`.

### v0.1.4 (2022-05-12)

**New Features**

- Added the `PauseOnTaskSwitch` setting with the `-p` option to enable game pause during task switching.

**Bug Fixes**

- Fixed bugs where the game would exit early and crash upon exit.

**Changes**

- Removed unnecessary virtual functions to improve performance.
- Removed the unused Interface Sprite.
- Improved error handling.

### v0.1.3 (2022-05-09)

**New Features**

- Added support for command-line options.

**Bug Fixes**

- Fixed fullscreen crash.
- Fixed task switching issues.
- Fixed resolution duplicates in Graphics Options.

**Changes**

- Removed dependency on `Dsetup.dll` since checking DirectX is unnecessary on modern PCs.
- Removed exception handling to improve performance.

### v0.1.2 (2022-05-08)

**Bug Fixes**

- Fixed an issue where the game might crash upon exit.

**Changes**

- Default config files are now generated when no configuration file is found.
- Replaced remaining registry operations in the main function.
- Removed `FixedString`.

### v0.1.1 (2022-05-04)

**New Features**

- Added support for initialization file configuration.

**Bug Fixes**

- Fixed an issue where the game displayed incompletely in windowed mode.

**Changes**

- Removed some unknown class members.

### v0.1.0 (2022-05-03)

**Bug Fixes**

- Fixed a memory checking bug that caused incorrect results.
