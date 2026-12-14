#include "XText.h"
#include "XPathText.h"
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
        const XText gameDir = gamedata::GetGameDirectory(userDir);
        const XText modules = gamedata::IsInAppImage(runtimeBase)
                                        ? XPathText(ToPath(runtimeBase).parent_path(), true)
                                        : runtimeBase;
        config.SetPath(eConfigPath, utils::JoinPath(userDir, "Player.ini").CStr());
        config.SetPath(eLogPath, utils::JoinPath(userDir, "Player.log").CStr());
        config.SetPath(eRootPath, gameDir.CStr());
        config.SetPath(ePluginPath, utils::JoinPath(modules.CStr(), "Plugins", true).CStr());
        config.SetPath(eRenderEnginePath, utils::JoinPath(modules.CStr(), "RenderEngines", true).CStr());
        config.SetPath(eManagerPath, utils::JoinPath(modules.CStr(), "Managers", true).CStr());
        config.SetPath(eBuildingBlockPath, utils::JoinPath(modules.CStr(), "BuildingBlocks", true).CStr());
        config.SetPath(eSoundPath, utils::JoinPath(gameDir.CStr(), "Sounds", true).CStr());
        config.SetPath(eBitmapPath, utils::JoinPath(gameDir.CStr(), "Textures", true).CStr());
        config.SetPath(eDataPath, gameDir.CStr());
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
