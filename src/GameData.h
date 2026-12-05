#ifndef PLAYER_GAMEDATA_H
#define PLAYER_GAMEDATA_H

#include <string>
#include <vector>

// The per-user game data folder, which Ballance Installer fills from the
// player's original Ballance copy and the macOS Ballance app reads.
namespace gamedata
{
    // The files and folders of the original game that the player needs.
    extern const char *const kItems[];
    extern const int kItemCount;

    // The per-user Ballance folder, with a trailing separator, created if
    // missing: ~/Library/Application Support/Ballance/ on macOS.
    std::string GetUserDirectory();

    // The game data folder inside the user folder.
    std::string GetGameDirectory(const std::string &userDir);

    // True when gameDir holds base.cmo.
    bool HasGameData(const std::string &gameDir);

    // The items of kItems that sourceDir lacks.
    std::vector<std::string> FindMissingItems(const std::string &sourceDir);

    // Copies the items of sourceDir into gameDir, replacing what is there, and
    // keeps Database.tdb.original next to the copied Database.tdb.
    bool ImportGameData(const std::string &sourceDir, const std::string &gameDir, std::string &error);
}

#endif // PLAYER_GAMEDATA_H
