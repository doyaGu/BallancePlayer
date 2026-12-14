#include "XBuffer.h"
#include "XText.h"
#include "XPathText.h"
#include "GameData.h"
#include <filesystem>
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

    static fs::path ToPath(const XText &path)
    {
        fs::path result = fs::u8path(path.CStr());
        if (!result.has_filename() && result.has_parent_path())
            result = result.parent_path();
        return result;
    }

    XText GetUserDirectory()
    {
        char *path = SDL_GetPrefPath(NULL, "Ballance");
        if (!path)
            return XText();
        XText result = path;
        SDL_free(path);
        return result;
    }

    XText GetGameDirectory(const XText &userDir)
    {
        return XPathText((ToPath(userDir) / "Game"), true) + static_cast<char>(fs::path::preferred_separator);
    }

    bool IsInAppBundle(const XText &path)
    {
        for (fs::path dir = ToPath(path); dir.has_relative_path(); dir = dir.parent_path())
        {
            if (dir.filename() == "Contents" && dir.parent_path().extension() == ".app")
                return true;
        }
        return false;
    }

    bool IsInAppImage(const XText &executableDir)
    {
#if defined(__linux__)
        const char *appDir = SDL_getenv("APPDIR");
        return appDir && appDir[0] == '/' && ToPath(executableDir) == ToPath(appDir) / "usr" / "Bin";
#else
        (void)executableDir;
        return false;
#endif
    }

    XText GetInstallDirectory(const XText &executableDir, const XText &userDir)
    {
        if (IsInAppBundle(executableDir) || IsInAppImage(executableDir))
            return userDir.IsEmpty() ? XText() : GetGameDirectory(userDir);
        const fs::path dir = ToPath(executableDir);
        const fs::path target = HasGameData(executableDir) ? dir : dir.parent_path();
        return XPathText(target, true) + static_cast<char>(fs::path::preferred_separator);
    }

    XText ProgramPath(const XText &dir, const char *name)
    {
#if defined(_WIN32)
        return XPathText((ToPath(dir) / (XText(name) + ".exe").CStr()), true);
#else
        return XPathText((ToPath(dir) / name), true);
#endif
    }

    bool StartProgram(const XText &path, bool wait)
    {
        const char *args[] = {path.CStr(), NULL};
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

    bool HasGameData(const XText &gameDir)
    {
        std::error_code ec;
        return fs::is_regular_file(ToPath(gameDir) / "base.cmo", ec);
    }

    XBuffer<XText> FindMissingItems(const XText &sourceDir)
    {
        const fs::path source = ToPath(sourceDir);
        XBuffer<XText> missing;
        std::error_code ec;
        for (int i = 0; i < kItemCount; ++i)
        {
            if (!fs::exists(source / kItems[i], ec))
                missing.PushBack(kItems[i]);
        }
        return missing;
    }

    bool ImportGameData(const XText &sourceDir, const XText &gameDir, XText &error)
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
            error = XPathText(target, true) + ": " + XErrorText(ec);
            return false;
        }
        XBuffer<fs::path> items;
        for (int i = 0; i < kItemCount; ++i)
        {
            const fs::path from = source / kItems[i];
            if (!fs::exists(from, ec))
                continue;
            fs::copy(from, staging / kItems[i], fs::copy_options::recursive, ec);
            if (ec)
            {
                error = XText(kItems[i]) + ": " + XErrorText(ec);
                fs::remove_all(staging, ec);
                return false;
            }
            items.PushBack(kItems[i]);
        }
        if (fs::exists(staging / "Database.tdb", ec))
        {
            fs::copy_file(staging / "Database.tdb", staging / "Database.tdb.original", ec);
            items.PushBack("Database.tdb.original");
        }

        for (const fs::path &item : items)
        {
            fs::remove_all(target / item, ec);
            fs::rename(staging / item, target / item, ec);
            if (ec)
            {
                error = XPathText(item, true) + ": " + XErrorText(ec);
                fs::remove_all(staging, ec);
                return false;
            }
        }
        fs::remove_all(staging, ec);
        return true;
    }
}
