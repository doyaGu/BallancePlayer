#include "GameData.h"

#include <filesystem>
#include <system_error>

#include <SDL3/SDL_filesystem.h>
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
        const fs::path staging = target.parent_path() / (target.filename().u8string() + ".importing");
        std::error_code ec;

        if (fs::equivalent(source, target, ec))
        {
            error = "The chosen folder is the game data folder itself.";
            return false;
        }

        // Copy into a staging folder first so a failed copy leaves no half-imported data.
        fs::remove_all(staging, ec);
        if (!fs::create_directories(staging, ec) && ec)
        {
            error = ec.message();
            return false;
        }
        for (int i = 0; i < kItemCount; ++i)
        {
            const fs::path from = source / kItems[i];
            if (!fs::exists(from, ec))
                continue;
            fs::copy(from, staging / kItems[i],
                     fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
            if (ec)
            {
                error = std::string(kItems[i]) + ": " + ec.message();
                fs::remove_all(staging, ec);
                return false;
            }
        }
        if (fs::exists(staging / "Database.tdb", ec))
            fs::copy_file(staging / "Database.tdb", staging / "Database.tdb.original", ec);

        fs::remove_all(target, ec);
        fs::rename(staging, target, ec);
        if (ec)
        {
            error = ec.message();
            fs::remove_all(staging, ec);
            return false;
        }
        return true;
    }
}
