#include "Installation.h"
#include "Utf8Path.h"

#include <stdio.h>
#include <stdexcept>
#ifndef _WIN32
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdint.h>
#endif

typedef XText Path;

static XText Decimal(unsigned long long value)
{
    char digits[24];
    snprintf(digits, sizeof(digits), "%llu", (unsigned long long)value);
    return digits;
}

static void Require(bool ok, const char *message)
{
    if (!ok) throw std::runtime_error(message);
}

#ifdef _WIN32
static XText Utf8(const wchar_t *value);
typedef unsigned __int64 UInt64;
const size_t rootLength = 3;
const DWORD directoryFlag = FILE_ATTRIBUTE_DIRECTORY;

static Path Absolute(const char *name, bool utf8)
{
    Require(name && *name, "empty component path");
    const UINT cp = utf8 ? CP_UTF8 : CP_ACP;
    const DWORD flags = utf8 ? MB_ERR_INVALID_CHARS : 0;
    int count = MultiByteToWideChar(cp, flags, name, -1, NULL, 0);
    Require(count > 0, "invalid component path");
    XBuffer<wchar_t> input(count);
    Require(MultiByteToWideChar(cp, flags, name, -1, &input[0], count) == count, "invalid component path");
    DWORD capacity = GetFullPathNameW(&input[0], 0, NULL, NULL);
    Require(capacity > 0, "cannot resolve component path");
    XBuffer<wchar_t> output(capacity);
    DWORD size = GetFullPathNameW(&input[0], capacity, &output[0], NULL);
    Require(size && size < capacity, "cannot resolve component path");
    Path path = Utf8(output.Data());
    Require(path.Size() >= 3 && path[1] == ':' && path[2] == '\\',
            "local drive path required");
    while (path.Size() > 3 && path[path.Size() - 1] == '\\')
        path.Resize(path.Size() - 1);
    return path;
}

static Path Parent(const Path &path)
{
    size_t end = path.FindLastOf('\\');
    return path.Substring(0, end > 2 ? end : 3);
}

static Path Name(const Path &path) { return path.Substring(path.FindLastOf('\\') + 1); }

static Path Join(const Path &dir, const Path &file)
{
    return dir + (dir.Size() == 3 ? "" : "\\") + file;
}

static XText Utf8(const wchar_t *value)
{
    int count = WideCharToMultiByte(CP_UTF8, 0, value, -1, NULL, 0, NULL, NULL);
    Require(count > 0, "invalid component name");
    XBuffer<char> bytes(count);
    Require(WideCharToMultiByte(CP_UTF8, 0, value, -1, &bytes[0], count, NULL, NULL) == count,
            "component name conversion failed");
    return &bytes[0];
}

static DWORD Attributes(const Path &path, bool plain = false)
{
    DWORD attr = GetFileAttributesW(PlayerWidePath(path.CStr()).Data());
    if (attr == DWORD(-1)) {
        DWORD err = GetLastError();
        Require(err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND,
                "cannot inspect installation path");
        return 0;
    }
    Require(!plain || !(attr & FILE_ATTRIBUTE_REPARSE_POINT), "redirected installation metadata");
    return attr;
}

struct Handle
{
    HANDLE value;
    explicit Handle(HANDLE h) : value(h) {}
    ~Handle() { if (value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};

static Path Directory(const Path &dir, bool resolve)
{
    Handle file(CreateFileW(PlayerWidePath(dir.CStr()).Data(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL));
    BY_HANDLE_FILE_INFORMATION info;
    Require(file.value != INVALID_HANDLE_VALUE && GetFileInformationByHandle(file.value, &info)
            && (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            && (info.nFileIndexHigh || info.nFileIndexLow), "cannot identify component directory");
    if (!resolve)
        return Decimal(info.dwVolumeSerialNumber) + "-" +
               Decimal((UInt64(info.nFileIndexHigh) << 32) | info.nFileIndexLow);

    typedef DWORD (WINAPI *FinalPath)(HANDLE, LPWSTR, DWORD, DWORD);
    FinalPath finalPath = (FinalPath)GetProcAddress(GetModuleHandleA("kernel32.dll"),
                                                   "GetFinalPathNameByHandleW");
    if (finalPath) {
        DWORD capacity = finalPath(file.value, NULL, 0, 0);
        Require(capacity > 0, "cannot resolve installation path");
        XBuffer<wchar_t> storage(capacity);
        wchar_t *buf = &storage[0];
        DWORD len = finalPath(file.value, buf, capacity, 0);
        Require(len >= 7 && len < capacity && !wcsncmp(buf, L"\\\\?\\", 4)
                && buf[5] == ':' && buf[6] == L'\\', "unsupported installation layout");
        return Utf8(buf + 4);
    }
    // XP has no final-path query. Accept plain directories only.
    for (Path p = dir; p.Size() > 3; p = Parent(p))
        Attributes(p, true);
    wchar_t buf[MAX_PATH];
    DWORD len = GetLongPathNameW(PlayerWidePath(dir.CStr()).Data(), buf, MAX_PATH);
    Require(len && len < MAX_PATH, "cannot resolve installation path");
    return Utf8(buf);
}

static Path Location(const Path &dir, const Path &suffix)
{
    XBuffer<wchar_t> folded = PlayerWidePath(suffix.CStr());
    Require(folded.Size() > 1 && CharUpperBuffW(&folded[0], (DWORD)folded.Size() - 1), "invalid component name");
    for (size_t j = 0; j < folded.Size(); ++j)
        if (folded[j] == L'\\') folded[j] = L'/';
    XText bytes = Utf8(folded.Data());
    UInt64 hash = 14695981039346656037ui64;
    for (size_t i = 0; i < bytes.Size(); ++i)
        hash = (hash ^ (unsigned char)bytes[i]) * 1099511628211ui64;
    return Directory(dir, false) + "-" + Decimal(hash);
}

static void EnsureDirectory(const Path &dir)
{
    if (!Attributes(dir, true))
        Require(CreateDirectoryW(PlayerWidePath(dir.CStr()).Data(), NULL) || GetLastError() == ERROR_ALREADY_EXISTS,
                "cannot create installation metadata");
    Require((Attributes(dir, true) & FILE_ATTRIBUTE_DIRECTORY) != 0, "invalid metadata directory");
}

static bool LockShared(const Path &path, XBuffer<HANDLE> &held)
{
    EnsureDirectory(Parent(Parent(path)));
    EnsureDirectory(Parent(path));
    Attributes(path, true);
    Handle lock(CreateFileW(PlayerWidePath(path.CStr()).Data(), GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS,
                            FILE_FLAG_OPEN_REPARSE_POINT, NULL));
    Require(lock.value != INVALID_HANDLE_VALUE, "installation lock unavailable");
    OVERLAPPED range = {0};
    if (!LockFileEx(lock.value, LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &range)) {
        Require(GetLastError() == ERROR_LOCK_VIOLATION, "installation lock failed");
        return false;
    }
    held.PushBack(lock.value);
    lock.value = INVALID_HANDLE_VALUE;
    return true;
}
static void ReleaseLock(HANDLE lock) { CloseHandle(lock); }
#else
typedef uint64_t UInt64;
const size_t rootLength = 1;
const unsigned directoryFlag = 2;

static Path Parent(const Path &path)
{
    size_t end = path.FindLastOf('/');
    return path.Substring(0, end ? end : 1);
}

static Path Name(const Path &path) { return path.Substring(path.FindLastOf('/') + 1); }
static Path Join(const Path &dir, const Path &leaf) { return dir == "/" ? dir + leaf : dir + "/" + leaf; }

static Path Absolute(const char *name, bool)
{
    Require(name && *name, "invalid component path");
    Path result = "/";
    if (*name != '/') {
        char *cwd = getcwd(NULL, 0);
        Require(cwd != NULL, "cannot read working directory");
        result = cwd;
        free(cwd);
    }
    Path input(name);
    for (size_t start = 0; start < input.Size();) {
        size_t end = input.Find('/', start);
        Path part = input.Substring(start, end - start);
        if (part == "..") result = Parent(result);
        else if (!part.IsEmpty() && part != ".") result = Join(result, part);
        if (end == Path::NPos) break;
        start = end + 1;
    }
    return result;
}

static unsigned Attributes(const Path &path, bool plain = false)
{
    struct stat info;
    if (lstat(path.CStr(), &info)) {
        Require(errno == ENOENT, "cannot inspect installation path");
        return 0;
    }
    if (S_ISLNK(info.st_mode))
        Require(!plain && stat(path.CStr(), &info) == 0, "redirected installation metadata");
    return S_ISDIR(info.st_mode) ? directoryFlag : 1;
}

static Path Directory(const Path &dir, bool resolve)
{
    struct stat info;
    Require(stat(dir.CStr(), &info) == 0 && S_ISDIR(info.st_mode) && info.st_ino, "cannot identify component directory");
    if (!resolve) return Decimal(info.st_dev) + "-" + Decimal(info.st_ino);
    char *resolved = realpath(dir.CStr(), NULL);
    Require(resolved != NULL, "cannot resolve installation path");
    Path result(resolved);
    free(resolved);
    return result;
}

static Path Location(const Path &dir, const Path &suffix)
{
    UInt64 hash = 14695981039346656037ULL;
    for (size_t i = 0; i < suffix.Size(); ++i)
        hash = (hash ^ (unsigned char)suffix[i]) * 1099511628211ULL;
    return Directory(dir, false) + "-" + Decimal(hash);
}

static void EnsureDirectory(const Path &dir)
{
    if (!Attributes(dir, true))
        Require(mkdir(dir.CStr(), 0777) == 0 || errno == EEXIST, "cannot create installation metadata");
    Require(Attributes(dir, true) == directoryFlag, "invalid metadata directory");
}

static bool LockShared(const Path &path, XBuffer<int> &held)
{
    EnsureDirectory(Parent(Parent(path)));
    EnsureDirectory(Parent(path));
    const int fd = open(path.CStr(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    Require(fd >= 0, "installation lock unavailable");
    if (flock(fd, LOCK_SH | LOCK_NB)) {
        const int error = errno;
        close(fd);
        Require(error == EWOULDBLOCK, "installation lock failed");
        return false;
    }
    held.PushBack(fd);
    return true;
}

static void ReleaseLock(int fd) { close(fd); }
#endif

struct InstallationLock
{
    Path key;
    Path path;

    bool operator==(const InstallationLock &other) const
    {
        return key == other.key && path == other.path;
    }
};

typedef XBuffer<InstallationLock> Locks;

// Acquire in lexical key order, independent of the caller's component order.
static const Path &AddLock(Locks &locks, const Path &key, const Path &path)
{
    size_t i = 0;
    while (i < locks.Size() && locks[i].key < key)
        ++i;
    const InstallationLock entry = {key, path};
    if (i == locks.Size())
        locks.PushBack(entry);
    else if (locks[i].key != key)
        locks.Insert(locks.Data() + i, entry);
    return locks[i].path;
}

static bool HasLock(const Locks &locks, const Path &key)
{
    for (size_t i = 0; i < locks.Size(); ++i)
        if (locks[i].key == key)
            return true;
    return false;
}

static Path Metadata(const Path &dir) { return Join(Join(dir, ".ballance"), "locks"); }

static void AddLocation(Locks &locks, const Path &base, const Path &leaf, Path suffix, bool missing)
{
    for (Path anchor = base; ; anchor = Parent(anchor)) {
        bool reserve = anchor == base && missing;
        Path meta = Metadata(anchor);
        if (reserve || (anchor != base && (Attributes(meta) & directoryFlag))) {
            Path key = "2-" + Location(anchor, suffix);
            Path path = Join(meta, key);
            if (reserve || Attributes(path + ".lock"))
                AddLock(locks, key, path);
        }
        if (anchor.Size() == rootLength) break;
        suffix = Name(anchor) + "/" + suffix;
    }
    Path key = "0-" + Location(base, leaf);
    AddLock(locks, key, Join(Metadata(base), key));
}

struct InstallationPlan
{
    Locks locks;
    XBuffer<Path> missing;
    explicit InstallationPlan(const XBuffer<Path> &paths)
    {
        for (size_t i = 0; i < paths.Size(); ++i) {
            Path p = paths[i];
            Path suffix = Name(p);
            while (!Attributes(Parent(p))) {
                Require(p != Parent(p), "installation volume unavailable");
                p = Parent(p);
                suffix = Name(p) + "/" + suffix;
            }
            Path parent = Directory(Parent(p), true);
            AddLocation(locks, parent, Name(p), suffix, paths[i] != p);
            if (Attributes(p)) {
                Path dir = Directory(p, true);
                if (dir != Join(parent, Name(p)) && dir.Size() > rootLength)
                    AddLocation(locks, Parent(dir), Name(dir), Name(dir), false);
                Path key = "1-" + Directory(dir, false);
                Path path = Join(Metadata(dir), key);
                Require(AddLock(locks, key, path) == path, "ambiguous component directory");
            } else {
                missing.PushBack(p);
            }
        }
    }
};

void PlayerInstallation::Acquire(const char *root, const XBuffer<XText> &components, bool utf8)
{
    Require(m_Locks.IsEmpty(), "installation already in use");
    XBuffer<Path> paths;
    for (size_t i = 0; i < components.Size(); ++i)
        paths.PushBack(Absolute(components[i].CStr(), utf8));
    Path game = Absolute(root, utf8);
    Path resolved = Directory(game, true);
    paths.PushBack(game);
    paths.PushBack(Join(Join(game, "ModLoader"), "Mods"));
    for (unsigned pass = 0; pass < 64; ++pass) {
        InstallationPlan plan(paths);
        PlayerInstallation pending;
        pending.m_Locks.Reserve(plan.locks.Size());
        for (const InstallationLock &lock : plan.locks)
            if (!LockShared(lock.path + ".lock", pending.m_Locks)) return;
        InstallationPlan check(paths);
        if (plan.locks != check.locks || plan.missing != check.missing) continue;
        for (const InstallationLock &lock : plan.locks)
            Require(!Attributes(lock.path + ".pending", true), "unfinished installation transaction");
        Require(Directory(game, true) == resolved &&
                HasLock(plan.locks, "1-" + Directory(resolved, false)), "game root changed");
        gameRoot = resolved;
        m_Locks.Swap(pending.m_Locks);
        return;
    }
    throw std::runtime_error("unstable installation layout");
}

void PlayerInstallation::Release()
{
    for (size_t i = 0; i < m_Locks.Size(); ++i) ReleaseLock(m_Locks[i]);
    Detach();
}

void PlayerInstallation::Detach()
{
    // Final quarantine deliberately leaves the handles owned by the process.
    m_Locks.Clear();
    gameRoot.Clear();
}
