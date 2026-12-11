#include "UserLayout.h"

#include <filesystem>
#include <system_error>

#include "GameConfig.h"
#include "GameData.h"
#include "Utils.h"

namespace fs = std::filesystem;

namespace userlayout
{
    static fs::path ToPath(const char *path)
    {
        return fs::u8path(utils::WithoutTrailingPathSeparator(path ? path : "").CStr());
    }

    bool UsesUserData(const char *runtimeBase)
    {
#if defined(__APPLE__)
        const fs::path resources = ToPath(runtimeBase);
        const fs::path contents = resources.parent_path();
        std::error_code ec;
        return resources.filename() == "Resources" && contents.filename() == "Contents" &&
               fs::is_directory(contents / "MacOS", ec) && !fs::exists(resources / "base.cmo", ec);
#else
        return gamedata::IsInAppImage(runtimeBase);
#endif
    }

    void Apply(CGameConfig &config, const char *runtimeBase, const char *userDir)
    {
        const std::string gameDir = gamedata::GetGameDirectory(userDir);
        const std::string modules = gamedata::IsInAppImage(runtimeBase)
                                        ? ToPath(runtimeBase).parent_path().u8string()
                                        : runtimeBase;
        config.SetPath(eConfigPath, utils::JoinPath(userDir, "Player.ini").CStr());
        config.SetPath(eLogPath, utils::JoinPath(userDir, "Player.log").CStr());
        config.SetPath(eRootPath, gameDir.c_str());
        config.SetPath(ePluginPath, utils::JoinPath(modules.c_str(), "Plugins", true).CStr());
        config.SetPath(eRenderEnginePath, utils::JoinPath(modules.c_str(), "RenderEngines", true).CStr());
        config.SetPath(eManagerPath, utils::JoinPath(modules.c_str(), "Managers", true).CStr());
        config.SetPath(eBuildingBlockPath, utils::JoinPath(modules.c_str(), "BuildingBlocks", true).CStr());
        config.SetPath(eSoundPath, utils::JoinPath(gameDir.c_str(), "Sounds", true).CStr());
        config.SetPath(eBitmapPath, utils::JoinPath(gameDir.c_str(), "Textures", true).CStr());
        config.SetPath(eDataPath, gameDir.c_str());
    }

    bool SeedConfig(const char *runtimeBase, const char *configPath)
    {
        const fs::path target = ToPath(configPath);
        const fs::path source = ToPath(runtimeBase) / "Player.ini";
        std::error_code ec;
        if (fs::exists(target, ec) || !fs::exists(source, ec))
            return true;
        return fs::copy_file(source, target, ec) && !ec;
    }
}
