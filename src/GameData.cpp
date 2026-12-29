#include "GameData.h"
#include "Utf8Path.h"
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_log.h>
#ifndef _WIN32
#include <sys/stat.h>
#include <errno.h>
#include <stdlib.h>
#endif

namespace gamedata
{
    struct GameItem
    {
        const char *name;
        bool directory;
    };

    static constexpr GameItem kItems[] = {
        {"3D Entities", true}, {"Sounds", true}, {"Text", true}, {"Textures", true},
        {"base.cmo", false}, {"Database.tdb", false}
    };
    static constexpr GameItem kOriginal = {"Database.tdb.original", false};
    static constexpr int kItemCount = sizeof(kItems) / sizeof(kItems[0]);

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
        for (const GameItem &item : kItems)
            if (!SDL_GetPathInfo(Join(sourceDir, item.name).CStr(), nullptr))
                missing.PushBack(item.name);
        return missing;
    }

    // Resolve aliases before comparing either root with the other's resource trees.
#ifdef _WIN32
    typedef XBuffer<wchar_t> PhysicalPath;
    struct Directory
    {
        PhysicalPath path;
        BY_HANDLE_FILE_INFORMATION info;
    };

    static bool Identify(const XText &dir, Directory &result)
    {
        HANDLE h = CreateFileW(PlayerWidePath(dir.CStr()).Data(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        const DWORD size = GetFinalPathNameByHandleW(h, nullptr, 0, VOLUME_NAME_NT);
        result.path.Resize(size);
        const DWORD length = size ? GetFinalPathNameByHandleW(h, result.path.Data(), size, VOLUME_NAME_NT) : 0;
        const bool ok = length && length < size && GetFileInformationByHandle(h, &result.info) &&
                        (result.info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
        CloseHandle(h);
        if (ok) result.path.Resize(length);
        return ok;
    }
#else
    typedef XText PhysicalPath;
    struct Directory
    {
        PhysicalPath path;
        struct stat info;
    };

    static bool Identify(const XText &dir, Directory &result)
    {
        if (stat(dir.CStr(), &result.info) || !S_ISDIR(result.info.st_mode)) return false;
        char *resolved = realpath(dir.CStr(), nullptr);
        if (!resolved) return false;
        result.path = resolved;
        free(resolved);
        return true;
    }
#endif

    static bool InsideResources(const PhysicalPath &path, PhysicalPath root)
    {
#ifdef _WIN32
        if (root[root.Size() - 1] != sep) root.PushBack(sep);
#else
        if (root.Back() != sep) root += sep;
#endif
        for (const GameItem &item : kItems)
        {
            if (!item.directory) continue;
#ifdef _WIN32
            const PhysicalPath name = PlayerWidePath(item.name);
            if (name.IsEmpty()) continue;
            PhysicalPath tree = root;
            tree.Append(name.begin(), name.end() - 1);
            const int n = static_cast<int>(tree.Size());
            if (path.Size() < tree.Size() || CompareStringOrdinal(path.Data(), n, tree.Data(), n, TRUE) != CSTR_EQUAL)
                continue;
#else
            const PhysicalPath tree = root + item.name;
            if (path.Size() < tree.Size() || memcmp(path.Data(), tree.Data(), tree.Size()) != 0) continue;
#endif
            if (path.Size() == tree.Size() || path[tree.Size()] == sep) return true;
        }
        return false;
    }

    static bool Independent(const XText &from, const XText &to)
    {
        Directory a, b;
        if (!Identify(from, a) || !Identify(to, b)) return false;
#ifdef _WIN32
        if (a.info.dwVolumeSerialNumber == b.info.dwVolumeSerialNumber &&
            a.info.nFileIndexHigh == b.info.nFileIndexHigh && a.info.nFileIndexLow == b.info.nFileIndexLow)
            return false;
#else
        if (a.info.st_dev == b.info.st_dev && a.info.st_ino == b.info.st_ino) return false;
#endif
        return !InsideResources(a.path, b.path) && !InsideResources(b.path, a.path);
    }

    static bool StageFile(const XText &from, const XText &to)
    {
        if (!SDL_CopyFile(from.CStr(), to.CStr())) return false;
#ifdef _WIN32
        // CopyFile can inherit read-only media attributes. Only touch our new copy.
        const XBuffer<wchar_t> path = PlayerWidePath(to.CStr());
        const DWORD attr = GetFileAttributesW(path.Data());
        if (attr == INVALID_FILE_ATTRIBUTES ||
            ((attr & FILE_ATTRIBUTE_READONLY) && !SetFileAttributesW(path.Data(), attr & ~FILE_ATTRIBUTE_READONLY)))
            return SDL_SetError("Cannot prepare staged file: %s", to.CStr());
#endif
        return true;
    }

    enum class Operation { Copy, Check, Remove };

    // Only a missing top-level item is optional. Never follow links during cleanup.
    static SDL_EnumerationResult SDLCALL CollectChild(void *data, const char *, const char *name)
    {
        static_cast<XBuffer<XText> *>(data)->PushBack(name);
        return SDL_ENUM_CONTINUE;
    }

    static bool WalkTree(Operation op, const XText &from, const XText &to = {},
                         const GameItem *expected = nullptr, bool *exists = nullptr)
    {
#ifdef _WIN32
        const XBuffer<wchar_t> path = PlayerWidePath(from.CStr());
        const DWORD attr = GetFileAttributesW(path.Data());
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
        if (expected && expected->directory != directory)
            return SDL_SetError("Expected %s: %s", expected->directory ? "directory" : "file", from.CStr());
#ifdef _WIN32
        // Renaming a directory does not prove that its children can be retired.
        if (op == Operation::Check)
        {
            if (!directory && (attr & FILE_ATTRIBUTE_READONLY))
                return SDL_SetError("Read-only file: %s", from.CStr());
            HANDLE h = CreateFileW(path.Data(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                   nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
            if (h == INVALID_HANDLE_VALUE)
                return SDL_SetError("Cannot replace %s", from.CStr());
            CloseHandle(h);
        }
#endif
        if (exists) *exists = true;
        if (!directory)
        {
            if (op == Operation::Check) return true;
            return op == Operation::Remove ? SDL_RemovePath(from.CStr()) : StageFile(from, to);
        }
        XBuffer<XText> children;
        if (!SDL_EnumerateDirectory(from.CStr(), CollectChild, &children)) return false;
        if (op == Operation::Copy && !SDL_CreateDirectory(to.CStr())) return false;
        for (const XText &child : children)
            if (!WalkTree(op, Join(from, child), op == Operation::Copy ? Join(to, child) : XText())) return false;
        return op != Operation::Remove || SDL_RemovePath(from.CStr());
    }

    static bool MoveItem(const XText &from, const XText &to)
    {
#ifdef _WIN32
        if (MoveFileW(PlayerWidePath(from.CStr()).Data(), PlayerWidePath(to.CStr()).Data())) return true;
        return SDL_SetError("Cannot move %s to %s (%lu)", from.CStr(), to.CStr(), GetLastError());
#else
        struct stat info;
        if (!lstat(to.CStr(), &info) || errno != ENOENT)
            return SDL_SetError("Destination unavailable: %s", to.CStr());
        return SDL_RenamePath(from.CStr(), to.CStr());
#endif
    }

    struct ImportItem
    {
        const GameItem *spec;
        bool backedUp;
        bool installed;
    };

    static bool RollbackImport(const ImportItem *items, int count, const XText &target, const XText &staging,
                               const XText &item, XText &error)
    {
        const XText backup = Join(staging, "previous");
        error = item + ": " + SDL_GetError();
        bool restored = true;
        for (int i = count - 1; i >= 0; --i)
        {
            const ImportItem &entry = items[i];
            const XText dest = Join(target, entry.spec->name);
            if (entry.installed && !MoveItem(dest, Join(staging, entry.spec->name)))
                restored = false;
            else if (entry.backedUp && !MoveItem(Join(backup, entry.spec->name), dest))
                restored = false;
        }
        if (!restored || !WalkTree(Operation::Remove, staging))
            error += XText(". Recovery files retained in ") + staging;
        return false;
    }

    bool ImportGameData(const XText &sourceDir, const XText &gameDir, XText &error)
    {
        const XText source = Trim(sourceDir), target = Trim(gameDir);
        const XText staging = Join(target, ".ballance-import");
        if (source.IsEmpty() || target.IsEmpty() || !SDL_CreateDirectory(target.CStr()) ||
            !Independent(source, target))
        {
            error = "Choose accessible source and game directories with non-overlapping resource trees.";
            return false;
        }
        // Never discard an existing import or data belonging to another process.
#ifdef _WIN32
        const bool created = CreateDirectoryW(PlayerWidePath(staging.CStr()).Data(), nullptr) != 0;
#else
        const bool created = mkdir(staging.CStr(), 0777) == 0;
#endif
        if (!created)
        {
            error = XText("Cannot create import directory: ") + staging;
            return false;
        }
        const XText backup = Join(staging, "previous");
        ImportItem items[kItemCount + 1] = {};
        int count = 0;
        for (const GameItem &item : kItems)
        {
            bool exists;
            if (!WalkTree(Operation::Copy, Join(source, item.name), Join(staging, item.name), &item, &exists))
                return RollbackImport(items, count, target, staging, item.name, error);
            if (exists) items[count++].spec = &item;
        }
        const XText db = Join(staging, "Database.tdb");
        if (SDL_GetPathInfo(db.CStr(), nullptr))
        {
            if (!StageFile(db, Join(staging, kOriginal.name))) return RollbackImport(items, count, target, staging, db, error);
            items[count++].spec = &kOriginal;
        }
        if (!SDL_CreateDirectory(backup.CStr())) return RollbackImport(items, count, target, staging, backup, error);
        for (int i = 0; i < count; ++i)
        {
            ImportItem &entry = items[i];
            const XText dest = Join(target, entry.spec->name);
            bool exists;
            if (!WalkTree(Operation::Check, dest, {}, entry.spec, &exists)) return RollbackImport(items, count, target, staging, entry.spec->name, error);
            if (exists)
            {
                if (!MoveItem(dest, Join(backup, entry.spec->name))) return RollbackImport(items, count, target, staging, entry.spec->name, error);
                entry.backedUp = true;
            }
            if (!MoveItem(Join(staging, entry.spec->name), dest)) return RollbackImport(items, count, target, staging, entry.spec->name, error);
            entry.installed = true;
        }
        if (!HasGameData(target))
        {
            SDL_SetError("Missing or invalid base.cmo");
            return RollbackImport(items, count, target, staging, "base.cmo", error);
        }
        // Publication is complete. A cleanup error must not trigger a partial rollback.
        if (!WalkTree(Operation::Remove, staging))
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Cannot clean up %s: %s", staging.CStr(), SDL_GetError());
        return true;
    }
}
