#include "GameData.h"
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_error.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/stat.h>
#include <errno.h>
#endif

namespace gamedata
{
    const char *const kItems[] = {"3D Entities", "Sounds", "Text", "Textures", "base.cmo", "Database.tdb"};
    const int kItemCount = sizeof(kItems) / sizeof(kItems[0]);

#ifdef _WIN32
    static const char sep = '\\';
#else
    static const char sep = '/';
#endif

    static XText Trim(XText path)
    {
        while (path.Size() > 1 && (path.Back() == '/' || path.Back() == '\\'))
        {
            if (path.Size() == 3 && path[1] == ':') break;
            path.Resize(path.Size() - 1);
        }
        return path;
    }

    static XText Join(const XText &dir, const XText &file)
    {
        if (dir.IsEmpty() || dir.Back() == '/' || dir.Back() == '\\') return dir + file;
        return dir + sep + file;
    }

    static XText Parent(const XText &path)
    {
        const size_t end = path.FindLastOf("/\\");
        if (end == XText::NPos) return {};
        return path.Substring(0, end == 0 || (end == 2 && path[1] == ':') ? end + 1 : end);
    }

    static XText Name(const XText &path)
    {
        const size_t end = path.FindLastOf("/\\");
        return end == XText::NPos ? path : path.Substring(end + 1);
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
        return Join(userDir, "Game") + sep;
    }

    bool IsInAppBundle(const XText &path)
    {
        for (XText dir = Trim(path); !dir.IsEmpty();)
        {
            const XText parent = Parent(dir);
            if (dir == parent) break;
            const XText app = Name(parent);
            if (Name(dir) == "Contents" && app.Size() > 4 && app.Substring(app.Size() - 4) == ".app")
                return true;
            dir = parent;
        }
        return false;
    }

    bool IsInAppImage(const XText &executableDir)
    {
#if defined(__linux__)
        const char *appDir = SDL_getenv("APPDIR");
        return appDir && appDir[0] == '/' && Trim(executableDir) == Join(appDir, "usr/Bin");
#else
        (void)executableDir;
        return false;
#endif
    }

    XText GetInstallDirectory(const XText &executableDir, const XText &userDir)
    {
        if (IsInAppBundle(executableDir) || IsInAppImage(executableDir))
            return userDir.IsEmpty() ? XText() : GetGameDirectory(userDir);
        const XText dir = Trim(executableDir);
        return Join(HasGameData(dir) ? dir : Parent(dir), "");
    }

    XText ProgramPath(const XText &dir, const char *name)
    {
#if defined(_WIN32)
        return Join(dir, XText(name) + ".exe");
#else
        return Join(dir, name);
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
        SDL_PathInfo info;
        return SDL_GetPathInfo(Join(gameDir, "base.cmo").CStr(), &info) && info.type == SDL_PATHTYPE_FILE;
    }

    XBuffer<XText> FindMissingItems(const XText &sourceDir)
    {
        XBuffer<XText> missing;
        for (int i = 0; i < kItemCount; ++i)
            if (!SDL_GetPathInfo(Join(sourceDir, kItems[i]).CStr(), nullptr))
                missing.PushBack(kItems[i]);
        return missing;
    }

    // Check physical identity before staging. Never recurse through linked entries.
#ifdef _WIN32
    static XBuffer<wchar_t> Wide(const XText &path)
    {
        int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.CStr(), -1, nullptr, 0);
        XBuffer<wchar_t> result(count ? count : 1, 0);
        if (count) MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.CStr(), -1, &result[0], count);
        return result;
    }

    static bool Identify(const XText &dir, BY_HANDLE_FILE_INFORMATION &info)
    {
        HANDLE h = CreateFileW(&Wide(dir)[0], 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        const bool ok = GetFileInformationByHandle(h, &info) != 0;
        CloseHandle(h);
        return ok;
    }
#endif

    static bool Distinct(const XText &from, const XText &to)
    {
#ifdef _WIN32
        BY_HANDLE_FILE_INFORMATION a, b;
        return Identify(from, a) && Identify(to, b) &&
               (a.dwVolumeSerialNumber != b.dwVolumeSerialNumber ||
                a.nFileIndexHigh != b.nFileIndexHigh || a.nFileIndexLow != b.nFileIndexLow);
#else
        struct stat a, b;
        return !stat(from.CStr(), &a) && !stat(to.CStr(), &b) &&
               (a.st_dev != b.st_dev || a.st_ino != b.st_ino);
#endif
    }

    // Empty destination means remove. Enumerate children before modifying a directory.
    static bool CopyOrRemoveTree(const XText &from, const XText &to = {})
    {
#ifdef _WIN32
        const DWORD attr = GetFileAttributesW(&Wide(from)[0]);
        if (attr == INVALID_FILE_ATTRIBUTES)
            return to.IsEmpty() && GetLastError() == ERROR_FILE_NOT_FOUND;
        if (attr & FILE_ATTRIBUTE_REPARSE_POINT)
            return SDL_SetError("Linked entry: %s", from.CStr());
        const bool directory = (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
        struct stat info;
        if (lstat(from.CStr(), &info)) return to.IsEmpty() && errno == ENOENT;
        if (!S_ISDIR(info.st_mode) && !S_ISREG(info.st_mode))
            return SDL_SetError("Unsupported entry: %s", from.CStr());
        const bool directory = S_ISDIR(info.st_mode);
#endif
        if (!directory)
            return to.IsEmpty() ? SDL_RemovePath(from.CStr()) : SDL_CopyFile(from.CStr(), to.CStr());
        XBuffer<XText> children;
        if (!SDL_EnumerateDirectory(from.CStr(), [](void *data, const char *, const char *name) {
                static_cast<XBuffer<XText> *>(data)->PushBack(name);
                return SDL_ENUM_CONTINUE;
            }, &children)) return false;
        if (!to.IsEmpty() && !SDL_CreateDirectory(to.CStr())) return false;
        for (const auto &child : children)
            if (!CopyOrRemoveTree(Join(from, child), to.IsEmpty() ? XText() : Join(to, child))) return false;
        return !to.IsEmpty() || SDL_RemovePath(from.CStr());
    }

    bool ImportGameData(const XText &sourceDir, const XText &gameDir, XText &error)
    {
        const XText source = Trim(sourceDir), target = Trim(gameDir);
        const XText staging = Join(target, ".ballance-import");
        if (source.IsEmpty() || target.IsEmpty() || !SDL_CreateDirectory(target.CStr()) ||
            !Distinct(source, target))
        {
            error = "Choose distinct, accessible source and game directories.";
            return false;
        }
        // Never discard an existing import or data belonging to another process.
#ifdef _WIN32
        const bool created = CreateDirectoryW(&Wide(staging)[0], nullptr) != 0;
#else
        const bool created = mkdir(staging.CStr(), 0777) == 0;
#endif
        if (!created)
        {
            error = XText("Cannot create import directory: ") + staging;
            return false;
        }
        auto fail = [&](const XText &item) {
            error = item + ": " + SDL_GetError();
            CopyOrRemoveTree(staging);
            return false;
        };
        XBuffer<XText> items;
        for (int i = 0; i < kItemCount; ++i)
        {
            const XText from = Join(source, kItems[i]);
            if (!SDL_GetPathInfo(from.CStr(), nullptr)) continue;
            if (!CopyOrRemoveTree(from, Join(staging, kItems[i]))) return fail(kItems[i]);
            items.PushBack(kItems[i]);
        }
        const XText db = Join(staging, "Database.tdb");
        if (SDL_GetPathInfo(db.CStr(), nullptr))
        {
            if (!SDL_CopyFile(db.CStr(), (db + ".original").CStr())) return fail(db);
            items.PushBack("Database.tdb.original");
        }
        for (const auto &item : items)
        {
            const XText dest = Join(target, item);
            if (!CopyOrRemoveTree(dest) || !SDL_RenamePath(Join(staging, item).CStr(), dest.CStr()))
                return fail(item);
        }
        return SDL_RemovePath(staging.CStr());
    }
}
