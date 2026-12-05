#ifndef PLAYER_USERLAYOUT_H
#define PLAYER_USERLAYOUT_H

class CGameConfig;

// The macOS app bundle carries the runtime but none of the original game's
// data. It keeps the game data, Player.ini and Player.log in the per-user
// Ballance folder, where Ballance Installer imports the data.
namespace userlayout
{
    // True when runtimeBase is Contents/Resources/ of an app bundle that does
    // not embed the game data itself.
    bool IsBundleWithoutGameData(const char *runtimeBase);

    // Points the configuration, log and game data at userDir and the engine
    // modules at runtimeBase. Command-line path options still apply on top.
    void Apply(CGameConfig &config, const char *runtimeBase, const char *userDir);

    // Copies the bundled default Player.ini to configPath unless a file is there.
    bool SeedConfig(const char *runtimeBase, const char *configPath);
}

#endif // PLAYER_USERLAYOUT_H
