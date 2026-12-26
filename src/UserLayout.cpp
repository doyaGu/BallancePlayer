#include "XText.h"
#include "UserLayout.h"
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>
#include "GameConfig.h"
#include "GameData.h"
#include "Utils.h"
#include <cstring>

namespace userlayout
{
    bool UsesUserData(const char *runtimeBase)
    {
#if defined(__APPLE__)
        const XString resources = utils::WithoutTrailingPathSeparator(runtimeBase);
        const XString contents = utils::GetFileDirectory(resources.CStr(), false);
        const char *name = utils::FindLastPathSeparator(resources.CStr());
        const char *parent = utils::FindLastPathSeparator(contents.CStr());
        return name && !strcmp(name + 1, "Resources") && parent && !strcmp(parent + 1, "Contents") &&
               utils::DirectoryExists(utils::JoinPath(contents.CStr(), "MacOS").CStr()) &&
               !utils::FileOrDirectoryExists(utils::JoinPath(resources.CStr(), "base.cmo").CStr());
#else
        return gamedata::IsInAppImage(runtimeBase);
#endif
    }

    void Apply(CGameConfig &config, const char *runtimeBase, const char *userDir)
    {
        const XText gameDir = gamedata::GetGameDirectory(userDir);
        const XText modules = gamedata::IsInAppImage(runtimeBase)
                                        ? utils::GetFileDirectory(utils::WithoutTrailingPathSeparator(runtimeBase).CStr(), false).CStr()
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
        const XString source = utils::JoinPath(runtimeBase, "Player.ini");
        if (SDL_GetPathInfo(configPath, nullptr) || !SDL_GetPathInfo(source.CStr(), nullptr))
            return true;
        // A concurrent first launch may have just created the user's config.
        size_t length = 0;
        void *bytes = SDL_LoadFile(source.CStr(), &length);
        if (!bytes) return false;
        SDL_IOStream *file = SDL_IOFromFile(configPath, "wbx");
        if (!file) {
            SDL_free(bytes);
            return SDL_GetPathInfo(configPath, nullptr);
        }
        const bool written = SDL_WriteIO(file, bytes, length) == length;
        SDL_free(bytes);
        return SDL_CloseIO(file) && written;
    }
}
