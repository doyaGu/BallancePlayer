#include "GameData.h"

#include <filesystem>
#include <vector>
#include <system_error>

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_stdinc.h>

namespace fs = std::filesystem;

namespace gamedata
{
    const char *const kItems[] = {"3D Entities", "Sounds", "Text", "Textures", "base.cmo", "Database.tdb"};
    const int kItemCount = sizeof(kItems) / sizeof(kItems[0]);

    static fs::path ToPath(const std::string &path)
    {
        fs::path result = fs::u8path(path);
        if (!result.has_filename() && result.has_parent_path())
            result = result.parent_path();
        return result;
    }

    std::string GetUserDirectory()
    {
        char *path = SDL_GetPrefPath(NULL, "Ballance");
        if (!path)
            return std::string();
        std::string result = path;
        SDL_free(path);
        return result;
    }

    std::string GetGameDirectory(const std::string &userDir)
    {
        return (ToPath(userDir) / "Game").u8string() + static_cast<char>(fs::path::preferred_separator);
    }

    bool IsInAppBundle(const std::string &path)
    {
        for (fs::path dir = ToPath(path); dir.has_relative_path(); dir = dir.parent_path())
        {
            if (dir.filename() == "Contents" && dir.parent_path().extension() == ".app")
                return true;
        }
        return false;
    }

    bool IsInAppImage(const std::string &executableDir)
    {
#if defined(__linux__)
        const char *appDir = SDL_getenv("APPDIR");
        return appDir && appDir[0] == '/' && ToPath(executableDir) == ToPath(appDir) / "usr" / "Bin";
#else
        (void)executableDir;
        return false;
#endif
    }

    std::string GetInstallDirectory(const std::string &executableDir, const std::string &userDir)
    {
        if (IsInAppBundle(executableDir) || IsInAppImage(executableDir))
            return userDir.empty() ? std::string() : GetGameDirectory(userDir);
        const fs::path dir = ToPath(executableDir);
        const fs::path target = HasGameData(executableDir) ? dir : dir.parent_path();
        return target.u8string() + static_cast<char>(fs::path::preferred_separator);
    }

    std::string ProgramPath(const std::string &dir, const char *name)
    {
#if defined(_WIN32)
        return (ToPath(dir) / (std::string(name) + ".exe")).u8string();
#else
        return (ToPath(dir) / name).u8string();
#endif
    }

    bool StartProgram(const std::string &path, bool wait)
    {
        const char *args[] = {path.c_str(), NULL};
        const SDL_PropertiesID props = SDL_CreateProperties();
        SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)args);
        SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, !wait);
        SDL_Process *process = SDL_CreateProcessWithProperties(props);
        SDL_DestroyProperties(props);
        if (!process)
            return false;
        const bool started = !wait || SDL_WaitProcess(process, true, NULL);
        SDL_DestroyProcess(process);
        return started;
    }

    bool HasGameData(const std::string &gameDir)
    {
        std::error_code ec;
        return fs::is_regular_file(ToPath(gameDir) / "base.cmo", ec);
    }

    std::vector<std::string> FindMissingItems(const std::string &sourceDir)
    {
        const fs::path source = ToPath(sourceDir);
        std::vector<std::string> missing;
        std::error_code ec;
        for (int i = 0; i < kItemCount; ++i)
        {
            if (!fs::exists(source / kItems[i], ec))
                missing.push_back(kItems[i]);
        }
        return missing;
    }

    bool ImportGameData(const std::string &sourceDir, const std::string &gameDir, std::string &error)
    {
        const fs::path source = ToPath(sourceDir);
        const fs::path target = ToPath(gameDir);
        const fs::path staging = target / ".ballance-import";
        std::error_code ec;

        if (fs::equivalent(source, target, ec))
        {
            error = "The chosen folder is the game data folder itself.";
            return false;
        }

        // Copy everything into a staging folder first, so a failed copy
        // leaves the installed data as it was.
        fs::remove_all(staging, ec);
        if (!fs::create_directories(staging, ec) && ec)
        {
            error = target.u8string() + ": " + ec.message();
            return false;
        }
        std::vector<fs::path> items;
        for (int i = 0; i < kItemCount; ++i)
        {
            const fs::path from = source / kItems[i];
            if (!fs::exists(from, ec))
                continue;
            fs::copy(from, staging / kItems[i], fs::copy_options::recursive, ec);
            if (ec)
            {
                error = std::string(kItems[i]) + ": " + ec.message();
                fs::remove_all(staging, ec);
                return false;
            }
            items.push_back(kItems[i]);
        }
        if (fs::exists(staging / "Database.tdb", ec))
        {
            fs::copy_file(staging / "Database.tdb", staging / "Database.tdb.original", ec);
            items.push_back("Database.tdb.original");
        }

        for (const fs::path &item : items)
        {
            fs::remove_all(target / item, ec);
            fs::rename(staging / item, target / item, ec);
            if (ec)
            {
                error = item.u8string() + ": " + ec.message();
                fs::remove_all(staging, ec);
                return false;
            }
        }
        fs::remove_all(staging, ec);
        return true;
    }
}
