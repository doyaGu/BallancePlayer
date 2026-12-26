#include "GameData.h"
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_log.h>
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

    enum class Operation { Copy, Check, Remove };

    // Only a missing top-level item is optional. Never follow links during cleanup.
    static bool WalkTree(Operation op, const XText &from, const XText &to = {}, bool *exists = nullptr)
    {
#ifdef _WIN32
        const auto path = Wide(from);
        const DWORD attr = GetFileAttributesW(&path[0]);
        if (attr == INVALID_FILE_ATTRIBUTES)
        {
            if (!exists || GetLastError() != ERROR_FILE_NOT_FOUND)
                return SDL_SetError("Cannot inspect %s", from.CStr());
            *exists = false;
            return true;
        }
        if (attr & FILE_ATTRIBUTE_REPARSE_POINT)
            return SDL_SetError("Linked entry: %s", from.CStr());
        const bool directory = (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
        // Renaming a directory does not prove that its children can be retired.
        if (op == Operation::Check)
        {
            if (!directory && (attr & FILE_ATTRIBUTE_READONLY))
                return SDL_SetError("Read-only file: %s", from.CStr());
            HANDLE h = CreateFileW(&path[0], DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                   nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
            if (h == INVALID_HANDLE_VALUE)
                return SDL_SetError("Cannot replace %s", from.CStr());
            CloseHandle(h);
        }
#else
        struct stat info;
        if (lstat(from.CStr(), &info))
        {
            if (!exists || errno != ENOENT)
                return SDL_SetError("Cannot inspect %s", from.CStr());
            *exists = false;
            return true;
        }
        if (!S_ISDIR(info.st_mode) && !S_ISREG(info.st_mode))
            return SDL_SetError("Unsupported entry: %s", from.CStr());
        const bool directory = S_ISDIR(info.st_mode);
#endif
        if (exists) *exists = true;
        if (!directory)
        {
            if (op == Operation::Check) return true;
            return op == Operation::Remove ? SDL_RemovePath(from.CStr()) : SDL_CopyFile(from.CStr(), to.CStr());
        }
        XBuffer<XText> children;
        if (!SDL_EnumerateDirectory(from.CStr(), [](void *data, const char *, const char *name) {
                static_cast<XBuffer<XText> *>(data)->PushBack(name);
                return SDL_ENUM_CONTINUE;
            }, &children)) return false;
        if (op == Operation::Copy && !SDL_CreateDirectory(to.CStr())) return false;
        for (const auto &child : children)
            if (!WalkTree(op, Join(from, child), op == Operation::Copy ? Join(to, child) : XText())) return false;
        return op != Operation::Remove || SDL_RemovePath(from.CStr());
    }

    static bool MoveItem(const XText &from, const XText &to)
    {
#ifdef _WIN32
        if (MoveFileW(&Wide(from)[0], &Wide(to)[0])) return true;
        return SDL_SetError("Cannot move %s to %s (%lu)", from.CStr(), to.CStr(), GetLastError());
#else
        struct stat info;
        if (!lstat(to.CStr(), &info) || errno != ENOENT)
            return SDL_SetError("Destination unavailable: %s", to.CStr());
        return SDL_RenamePath(from.CStr(), to.CStr());
#endif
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
        const XText backup = Join(staging, "previous");
        struct Item
        {
            XText name;
            bool backedUp = false;
            bool installed = false;
        };
        Item items[kItemCount + 1];
        int count = 0;
        auto fail = [&](const XText &item) {
            error = item + ": " + SDL_GetError();
            bool restored = true;
            for (int i = count - 1; i >= 0; --i)
            {
                const Item &entry = items[i];
                const XText dest = Join(target, entry.name);
                if (entry.installed && !MoveItem(dest, Join(staging, entry.name)))
                    restored = false;
                else if (entry.backedUp && !MoveItem(Join(backup, entry.name), dest))
                    restored = false;
            }
            if (!restored || !WalkTree(Operation::Remove, staging))
                error += XText(". Recovery files retained in ") + staging;
            return false;
        };
        for (int i = 0; i < kItemCount; ++i)
        {
            bool exists;
            if (!WalkTree(Operation::Copy, Join(source, kItems[i]), Join(staging, kItems[i]), &exists))
                return fail(kItems[i]);
            if (exists) items[count++].name = kItems[i];
        }
        const XText db = Join(staging, "Database.tdb");
        if (SDL_GetPathInfo(db.CStr(), nullptr))
        {
            if (!SDL_CopyFile(db.CStr(), (db + ".original").CStr())) return fail(db);
            items[count++].name = "Database.tdb.original";
        }
        if (!SDL_CreateDirectory(backup.CStr())) return fail(backup);
        for (int i = 0; i < count; ++i)
        {
            Item &entry = items[i];
            const XText dest = Join(target, entry.name);
            bool exists;
            if (!WalkTree(Operation::Check, dest, {}, &exists)) return fail(entry.name);
            if (exists)
            {
                if (!MoveItem(dest, Join(backup, entry.name))) return fail(entry.name);
                entry.backedUp = true;
            }
            if (!MoveItem(Join(staging, entry.name), dest)) return fail(entry.name);
            entry.installed = true;
        }
        if (!HasGameData(target))
        {
            SDL_SetError("Missing or invalid base.cmo");
            return fail("base.cmo");
        }
        // Publication is complete. A cleanup error must not trigger a partial rollback.
        if (!WalkTree(Operation::Remove, staging))
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot clean up %s: %s", staging.CStr(), SDL_GetError());
        return true;
    }
}
