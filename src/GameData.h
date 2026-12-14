#ifndef PLAYER_GAMEDATA_H
#define PLAYER_GAMEDATA_H

#include "XBuffer.h"
#include "XText.h"

// The game data folder, which Ballance Installer fills from the player's
// original Ballance copy: the package folder next to Bin on Windows and Linux,
// and the per-user folder that the macOS app and Linux AppImage read.
namespace gamedata
{
    // The files and folders of the original game that the player needs.
    extern const char *const kItems[];
    extern const int kItemCount;

    // The per-user Ballance folder, with a trailing separator, created if
    // missing: ~/Library/Application Support/Ballance/ on macOS.
    XText GetUserDirectory();

    // The game data folder inside the user folder.
    XText GetGameDirectory(const XText &userDir);

    // True when path lies inside a macOS .app bundle.
    bool IsInAppBundle(const XText &path);

    // True when this executable is in the Linux AppImage's AppDir.
    bool IsInAppImage(const XText &executableDir);

    // Where an installer in executableDir installs the game data: the user's
    // game folder for an app bundle, else the folder the player next to it
    // reads, which is executableDir itself when it holds base.cmo and its
    // parent otherwise. Empty when the user folder is needed but unknown.
    XText GetInstallDirectory(const XText &executableDir, const XText &userDir);

    // True when gameDir holds base.cmo.
    bool HasGameData(const XText &gameDir);

    // The items of kItems that sourceDir lacks.
    XBuffer<XText> FindMissingItems(const XText &sourceDir);

    // The path of a program named name in dir, with .exe on Windows.
    XText ProgramPath(const XText &dir, const char *name);

    // Wait for the program when it shares the AppImage's mounted files.
    bool StartProgram(const XText &path, bool wait = false);

    // Copies the items of sourceDir into gameDir, replacing those items and
    // leaving everything else in gameDir alone, and keeps Database.tdb.original
    // next to the copied Database.tdb. Nothing changes if a copy fails.
    bool ImportGameData(const XText &sourceDir, const XText &gameDir, XText &error);
}

#endif // PLAYER_GAMEDATA_H
