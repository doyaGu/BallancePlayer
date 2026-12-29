#ifndef PLAYER_INSTALLERFIXTURE_H
#define PLAYER_INSTALLERFIXTURE_H

// Independent installation protocol v1 peer, derived from the BML+ installer.
// Only the test installer uses this implementation. Player uses src/Installation.cpp.
#include "XBuffer.h"
#include "XPathText.h"
#include "XSmartPtr.h"
#include "XText.h"

#include <filesystem>
#include <stdexcept>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

struct InstallerFixture
{

    typedef std::filesystem::path Path;
    struct FileLock : XRefCount
    {
#ifdef _WIN32
        HANDLE handle;
        FileLock() : handle(INVALID_HANDLE_VALUE) {}
        ~FileLock()
        {
            if (handle != INVALID_HANDLE_VALUE)
                CloseHandle(handle);
        }
#else
        int handle;
        FileLock() : handle(-1) {}
        ~FileLock()
        {
            if (handle >= 0)
                close(handle);
        }
#endif
    };
    typedef XSmartPtr<FileLock> Lock;

    static XText Decimal(unsigned long long value)
    {
        char digits[24];
        snprintf(digits, sizeof(digits), "%llu", value);
        return digits;
    }

    static XText Identity(const Path &path)
    {
#ifdef _WIN32
        HANDLE h = CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                               OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            throw std::runtime_error("cannot identify component directory");
        BY_HANDLE_FILE_INFORMATION i{};
        BOOL ok = GetFileInformationByHandle(h, &i);
        CloseHandle(h);
        if (!ok || (!i.nFileIndexLow && !i.nFileIndexHigh))
            throw std::runtime_error("no stable file identity");
        return Decimal(i.dwVolumeSerialNumber) + "-" + Decimal((uint64_t(i.nFileIndexHigh) << 32) | i.nFileIndexLow);
#else
        struct stat st
        {
        };
        if (stat(path.c_str(), &st))
            throw std::runtime_error("directory identity");
        return Decimal(st.st_dev) + "-" + Decimal(st.st_ino);
#endif
    }
    static XText Location(const Path &parent, const Path &name)
    {
#ifdef _WIN32
        const DWORD length = DWORD(wcslen(name.c_str()));
        XBuffer<wchar_t> folded(length + 1);
        memcpy(folded.Data(), name.c_str(), (length + 1) * sizeof(wchar_t));
        if (!CharUpperBuffW(folded.Data(), length))
            throw std::runtime_error("invalid component name");
        for (DWORD i = 0; i < length; ++i)
            if (folded[i] == L'\\')
                folded[i] = L'/';
        const XText utf = XPathText(Path(folded.Data()), true);
#else
        const XText utf = XPathText(name, true);
#endif
        // False collisions can only serialize more operations. Records also bind the
        // exact name.
        uint64_t h = 14695981039346656037ULL;
        for (size_t j = 0; j < utf.Size(); ++j)
            h = (h ^ uint8_t(utf[j])) * 1099511628211ULL;
        return Identity(parent) + "-" + Decimal(h);
    }
    static void Plain(const Path &p)
    {
        std::filesystem::file_status s = std::filesystem::symlink_status(p);
        if (std::filesystem::is_symlink(s))
            throw std::runtime_error("linked installation metadata");
#ifdef _WIN32
        if (std::filesystem::exists(s) && (GetFileAttributesW(p.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT))
            throw std::runtime_error("redirected installation metadata");
#endif
    }
    static Lock Acquire(const Path &path, bool write)
    {
        Path dir = path.parent_path();
        Plain(dir.parent_path());
        Plain(dir);
        std::filesystem::create_directories(dir);
        Plain(path);
        Lock held(new FileLock);
#ifdef _WIN32
        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_ALWAYS, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            throw std::runtime_error("installation lock unavailable");
        held->handle = h;
        OVERLAPPED ov{};
        if (!LockFileEx(h, LOCKFILE_FAIL_IMMEDIATELY | (write ? LOCKFILE_EXCLUSIVE_LOCK : 0), 0, 1, 0, &ov))
        {
            if (GetLastError() == ERROR_LOCK_VIOLATION)
                return {};
            throw std::runtime_error("installation lock failed");
        }
#else
        int fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0)
            throw std::runtime_error("installation lock unavailable");
        held->handle = fd;
        if (flock(fd, (write ? LOCK_EX : LOCK_SH) | LOCK_NB))
        {
            if (errno == EWOULDBLOCK)
                return {};
            throw std::runtime_error("installation lock failed");
        }
#endif
        return held;
    }
    struct Use
    {
        XBuffer<Lock> held;
        XBuffer<Path> markers;
        explicit operator bool() const { return !held.IsEmpty(); }
    };
    struct Plan
    {
        struct Entry
        {
            XText key;
            Path path;
            bool operator==(const Entry &other) const { return key == other.key && path == other.path; }
        };
        XBuffer<Entry> locks;
        const Path &Add(const XText &key, const Path &path)
        {
            size_t i = 0;
            while (i < locks.Size() && locks[i].key < key)
                ++i;
            if (i == locks.Size())
                locks.PushBack({key, path});
            else if (locks[i].key != key)
                locks.Insert(locks.Data() + i, {key, path});
            return locks[i].path;
        }
        XBuffer<Path> missing;
        // If a parent is still missing, keep a lease on the whole unresolved
        // suffix as well as the next creatable directory. Later plans rediscover
        // these stable files even if another component has created that parent.
        // Scope the extra lock to this target, not its siblings or the volume.
        // A junction at the leaf resolves only after that component exists.
        // Collect both spellings so the physical path still sees reservations
        // taken when there was no directory identity to lock.
        void AddLocation(const Path &base, const Path &leaf, Path suffix, bool missingParent)
        {
            Path anchor = base;
            for (;;)
            {
                const bool reserve = anchor == base && missingParent;
                Path metadata = anchor / ".ballance/locks";
                if (reserve || (anchor != base && std::filesystem::is_directory(metadata)))
                {
                    XText key = "2-" + Location(anchor, suffix);
                    Path file = metadata / (key + ".lock").CStr();
                    if (reserve || std::filesystem::exists(file))
                        Add(key, file);
                }
                if (anchor == anchor.root_path() || anchor.parent_path() == anchor)
                    break;
                suffix = anchor.filename() / suffix;
                anchor = anchor.parent_path();
            }
            XText id = "0-" + Location(base, leaf);
            Add(id, base / ".ballance/locks" / (id + ".lock").CStr());
        }

        explicit Plan(const XBuffer<Path> &components)
        {
            for (Path p : components)
            {
                if (!p.is_absolute())
                    throw std::runtime_error("absolute component path required");
                p = p.lexically_normal();
                if (p.filename().empty())
                    p = p.parent_path();
                const Path target = p;
                while (!std::filesystem::exists(p.parent_path()))
                {
                    Path parent = p.parent_path();
                    if (parent.empty() || parent == p)
                        throw std::runtime_error("installation volume unavailable");
                    p = parent;
                }
                Path parent = std::filesystem::canonical(p.parent_path());
                AddLocation(parent, p.filename(), target.lexically_relative(p.parent_path()), target != p);
                if (std::filesystem::exists(p))
                {
                    Path dir = std::filesystem::canonical(p);
                    if (!std::filesystem::is_directory(dir))
                        throw std::runtime_error("component must be a directory");
                    if (dir != parent / p.filename() && !dir.filename().empty())
                        AddLocation(dir.parent_path(), dir.filename(), dir.filename(), false);
                    XText physical = "1-" + Identity(dir);
                    Path lock = dir / ".ballance/locks" / (physical + ".lock").CStr();
                    const Path &previous = Add(physical, lock);
                    if (previous != lock &&
                        !std::filesystem::equivalent(previous.parent_path().parent_path().parent_path(), dir))
                        throw std::runtime_error("ambiguous component");
                }
                else
                {
                    Plain(p);
                    missing.PushBack(p);
                }
            }
        }
    };
    static Use TryUse(const XBuffer<Path> &paths, bool exclusive = false, bool recovery = false)
    {
        if (paths.IsEmpty() || (recovery && !exclusive))
            throw std::runtime_error("invalid installation lock request");
        for (unsigned pass = 0; pass < 64; ++pass)
        {
            Plan plan(paths);
            Use use;
            for (const Plan::Entry &kv : plan.locks)
            {
                Lock lock = Acquire(kv.path, exclusive);
                if (!lock)
                    return {};
                use.held.PushBack(lock);
                Path marker = kv.path;
                marker.replace_extension(".pending");
                use.markers.PushBack(marker);
            }
            Plan check(paths);
            if (check.locks != plan.locks || check.missing != plan.missing)
                continue;
            if (!recovery)
                for (const Path &marker : use.markers)
                {
                    Plain(marker);
                    if (std::filesystem::exists(marker))
                        throw std::runtime_error("unfinished installation transaction");
                }
            if (exclusive && !plan.missing.IsEmpty())
            {
                for (const Path &p : plan.missing)
                    std::filesystem::create_directory(p);
                continue;
            }
            return use;
        }
        throw std::runtime_error("unstable installation layout");
    }
};

#endif // PLAYER_INSTALLERFIXTURE_H
