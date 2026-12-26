// Shared installation lease, protocol v1. Keep this reader VC6 compatible.
// The installer and SDL host share the same decimal identities and lock files.
#if defined(_MSC_VER) && _MSC_VER == 1200
// VC6 truncates template names in its debug symbol browser.
#pragma warning(disable: 4786)
#endif
#include "Installation.h"
#ifndef _WIN32
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdint.h>
#endif
#include <map>
#include <stdio.h>

namespace PlayerInstall {
namespace {

void Require(bool ok, const char *message)
{
    if (!ok) throw std::runtime_error(message);
}

#ifdef _WIN32
typedef std::wstring Path;
typedef unsigned __int64 UInt64;
const size_t rootLength = 3;
const DWORD directoryFlag = FILE_ATTRIBUTE_DIRECTORY;
#define NATIVE(s) L##s

Path Absolute(const char *name, bool utf8)
{
    Require(name && *name, "empty component path");
    const UINT cp = utf8 ? CP_UTF8 : CP_ACP;
    const DWORD flags = utf8 ? MB_ERR_INVALID_CHARS : 0;
    int count = MultiByteToWideChar(cp, flags, name, -1, NULL, 0);
    Require(count > 0, "invalid component path");
    std::vector<wchar_t> input(count);
    Require(MultiByteToWideChar(cp, flags, name, -1, &input[0], count) == count, "invalid component path");
    DWORD capacity = GetFullPathNameW(&input[0], 0, NULL, NULL);
    Require(capacity > 0, "cannot resolve component path");
    std::vector<wchar_t> output(capacity);
    DWORD size = GetFullPathNameW(&input[0], capacity, &output[0], NULL);
    Require(size && size < capacity, "cannot resolve component path");
    Path path(&output[0]);
    Require(path.size() >= 3 && path[1] == L':' && path[2] == L'\\',
            "local drive path required");
    while (path.size() > 3 && path[path.size() - 1] == L'\\')
        path.erase(path.size() - 1);
    return path;
}

Path Parent(const Path &path)
{
    size_t end = path.rfind(L'\\');
    return path.substr(0, end > 2 ? end : 3);
}

Path Name(const Path &path) { return path.substr(path.rfind(L'\\') + 1); }

Path Join(const Path &dir, const Path &file)
{
    return dir + (dir.size() == 3 ? L"" : L"\\") + file;
}

std::string Utf8(const Path &value)
{
    int count = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, NULL, 0, NULL, NULL);
    Require(count > 0, "invalid component name");
    std::vector<char> bytes(count);
    Require(WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, &bytes[0], count, NULL, NULL) == count,
            "component name conversion failed");
    return &bytes[0];
}

DWORD Attributes(const Path &path, bool plain = false)
{
    DWORD attr = GetFileAttributesW(path.c_str());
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

Path Decimal(UInt64 value)
{
    wchar_t digits[24];
    _ui64tow(value, digits, 10);
    return digits;
}

Path Directory(const Path &dir, bool resolve)
{
    Handle file(CreateFileW(dir.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL));
    BY_HANDLE_FILE_INFORMATION info;
    Require(file.value != INVALID_HANDLE_VALUE && GetFileInformationByHandle(file.value, &info)
            && (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            && (info.nFileIndexHigh || info.nFileIndexLow), "cannot identify component directory");
    if (!resolve)
        return Decimal(info.dwVolumeSerialNumber) + L"-" +
               Decimal((UInt64(info.nFileIndexHigh) << 32) | info.nFileIndexLow);

    typedef DWORD (WINAPI *FinalPath)(HANDLE, LPWSTR, DWORD, DWORD);
    FinalPath finalPath = (FinalPath)GetProcAddress(GetModuleHandleA("kernel32.dll"),
                                                   "GetFinalPathNameByHandleW");
    if (finalPath) {
        DWORD capacity = finalPath(file.value, NULL, 0, 0);
        Require(capacity > 0, "cannot resolve installation path");
        std::vector<wchar_t> storage(capacity);
        wchar_t *buf = &storage[0];
        DWORD len = finalPath(file.value, buf, capacity, 0);
        Require(len >= 7 && len < capacity && !wcsncmp(buf, L"\\\\?\\", 4)
                && buf[5] == L':' && buf[6] == L'\\', "unsupported installation layout");
        return buf + 4;
    }
    // XP has no final-path query. Accept plain directories only.
    for (Path p = dir; p.size() > 3; p = Parent(p))
        Attributes(p, true);
    wchar_t buf[MAX_PATH];
    DWORD len = GetLongPathNameW(dir.c_str(), buf, MAX_PATH);
    Require(len && len < MAX_PATH, "cannot resolve installation path");
    return buf;
}

Path Location(const Path &dir, const Path &suffix)
{
    std::vector<wchar_t> folded(suffix.begin(), suffix.end());
    Require(!folded.empty() && CharUpperBuffW(&folded[0], folded.size()), "invalid component name");
    for (size_t j = 0; j < folded.size(); ++j)
        if (folded[j] == L'\\') folded[j] = L'/';
    std::string bytes = Utf8(Path(&folded[0], folded.size()));
    UInt64 hash = 14695981039346656037ui64;
    for (size_t i = 0; i < bytes.size(); ++i)
        hash = (hash ^ (unsigned char)bytes[i]) * 1099511628211ui64;
    return Directory(dir, false) + L"-" + Decimal(hash);
}

void EnsureDirectory(const Path &dir)
{
    if (!Attributes(dir, true))
        Require(CreateDirectoryW(dir.c_str(), NULL) || GetLastError() == ERROR_ALREADY_EXISTS,
                "cannot create installation metadata");
    Require((Attributes(dir, true) & FILE_ATTRIBUTE_DIRECTORY) != 0, "invalid metadata directory");
}

bool LockShared(const Path &path, std::vector<HANDLE> &held)
{
    EnsureDirectory(Parent(Parent(path)));
    EnsureDirectory(Parent(path));
    Attributes(path, true);
    Handle lock(CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                            FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS,
                            FILE_FLAG_OPEN_REPARSE_POINT, NULL));
    Require(lock.value != INVALID_HANDLE_VALUE, "installation lock unavailable");
    OVERLAPPED range = {0};
    if (!LockFileEx(lock.value, LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &range)) {
        Require(GetLastError() == ERROR_LOCK_VIOLATION, "installation lock failed");
        return false;
    }
    held.push_back(lock.value);
    lock.value = INVALID_HANDLE_VALUE;
    return true;
}
void ReleaseLock(HANDLE lock) { CloseHandle(lock); }
#else
typedef std::string Path;
typedef uint64_t UInt64;
const size_t rootLength = 1;
const unsigned directoryFlag = 2;
#define NATIVE(s) s

Path Parent(const Path &path)
{
    size_t end = path.rfind('/');
    return path.substr(0, end ? end : 1);
}

Path Name(const Path &path) { return path.substr(path.rfind('/') + 1); }
Path Join(const Path &dir, const Path &leaf) { return dir == "/" ? dir + leaf : dir + "/" + leaf; }
Path Utf8(const Path &path) { return path; }

Path Absolute(const char *name, bool)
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
    for (size_t start = 0; start < input.size();) {
        size_t end = input.find('/', start);
        Path part = input.substr(start, end - start);
        if (part == "..") result = Parent(result);
        else if (!part.empty() && part != ".") result = Join(result, part);
        if (end == Path::npos) break;
        start = end + 1;
    }
    return result;
}

unsigned Attributes(const Path &path, bool plain = false)
{
    struct stat info;
    if (lstat(path.c_str(), &info)) {
        Require(errno == ENOENT, "cannot inspect installation path");
        return 0;
    }
    if (S_ISLNK(info.st_mode))
        Require(!plain && stat(path.c_str(), &info) == 0, "redirected installation metadata");
    return S_ISDIR(info.st_mode) ? directoryFlag : 1;
}

Path Directory(const Path &dir, bool resolve)
{
    struct stat info;
    Require(stat(dir.c_str(), &info) == 0 && S_ISDIR(info.st_mode) && info.st_ino, "cannot identify component directory");
    if (!resolve) return std::to_string(info.st_dev) + "-" + std::to_string(info.st_ino);
    char *resolved = realpath(dir.c_str(), NULL);
    Require(resolved != NULL, "cannot resolve installation path");
    Path result(resolved);
    free(resolved);
    return result;
}

Path Location(const Path &dir, const Path &suffix)
{
    UInt64 hash = 14695981039346656037ULL;
    for (unsigned char c : suffix) hash = (hash ^ c) * 1099511628211ULL;
    return Directory(dir, false) + "-" + std::to_string(hash);
}

void EnsureDirectory(const Path &dir)
{
    if (!Attributes(dir, true))
        Require(mkdir(dir.c_str(), 0777) == 0 || errno == EEXIST, "cannot create installation metadata");
    Require(Attributes(dir, true) == directoryFlag, "invalid metadata directory");
}

bool LockShared(const Path &path, std::vector<int> &held)
{
    EnsureDirectory(Parent(Parent(path)));
    EnsureDirectory(Parent(path));
    const int fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    Require(fd >= 0, "installation lock unavailable");
    if (flock(fd, LOCK_SH | LOCK_NB)) {
        const int error = errno;
        close(fd);
        Require(error == EWOULDBLOCK, "installation lock failed");
        return false;
    }
    held.push_back(fd);
    return true;
}

void ReleaseLock(int fd) { close(fd); }
#endif

typedef std::map<Path, Path> Locks;
Path Metadata(const Path &dir) { return Join(Join(dir, NATIVE(".ballance")), NATIVE("locks")); }

void AddLocation(Locks &locks, const Path &base, const Path &leaf, Path suffix, bool missing)
{
    for (Path anchor = base; ; anchor = Parent(anchor)) {
        bool reserve = anchor == base && missing;
        Path meta = Metadata(anchor);
        if (reserve || (anchor != base && (Attributes(meta) & directoryFlag))) {
            Path key = NATIVE("2-") + Location(anchor, suffix);
            Path path = Join(meta, key);
            if (reserve || Attributes(path + NATIVE(".lock")))
                locks.insert(Locks::value_type(key, path));
        }
        if (anchor.size() == rootLength) break;
        suffix = Name(anchor) + NATIVE("/") + suffix;
    }
    Path key = NATIVE("0-") + Location(base, leaf);
    locks.insert(Locks::value_type(key, Join(Metadata(base), key)));
}

struct Plan
{
    Locks locks;
    std::vector<Path> missing;
    explicit Plan(const std::vector<Path> &paths)
    {
        for (size_t i = 0; i < paths.size(); ++i) {
            Path p = paths[i];
            Path suffix = Name(p);
            while (!Attributes(Parent(p))) {
                Require(p != Parent(p), "installation volume unavailable");
                p = Parent(p);
                suffix = Name(p) + NATIVE("/") + suffix;
            }
            Path parent = Directory(Parent(p), true);
            AddLocation(locks, parent, Name(p), suffix, paths[i] != p);
            if (Attributes(p)) {
                Path dir = Directory(p, true);
                if (dir != Join(parent, Name(p)) && dir.size() > rootLength)
                    AddLocation(locks, Parent(dir), Name(dir), Name(dir), false);
                Path key = NATIVE("1-") + Directory(dir, false);
                Path path = Join(Metadata(dir), key);
                Locks::iterator it = locks.insert(Locks::value_type(key, path)).first;
                Require(it->second == path, "ambiguous component directory");
            } else {
                missing.push_back(p);
            }
        }
    }
};

} // namespace

void Use::Acquire(const char *root, const std::vector<std::string> &components, bool utf8)
{
    Require(m_Locks.empty(), "installation already in use");
    std::vector<Path> paths;
    for (size_t i = 0; i < components.size(); ++i)
        paths.push_back(Absolute(components[i].c_str(), utf8));
    Path game = Absolute(root, utf8);
    Path resolved = Directory(game, true);
    paths.push_back(game);
    paths.push_back(Join(Join(game, NATIVE("ModLoader")), NATIVE("Mods")));
    for (unsigned pass = 0; pass < 64; ++pass) {
        Plan plan(paths);
        Use pending;
        pending.m_Locks.reserve(plan.locks.size());
        Locks::const_iterator it;
        for (it = plan.locks.begin(); it != plan.locks.end(); ++it)
            if (!LockShared(it->second + NATIVE(".lock"), pending.m_Locks)) return;
        Plan check(paths);
        if (plan.locks != check.locks || plan.missing != check.missing) continue;
        for (it = plan.locks.begin(); it != plan.locks.end(); ++it)
            Require(!Attributes(it->second + NATIVE(".pending"), true), "unfinished installation transaction");
        Require(Directory(game, true) == resolved &&
                plan.locks.count(NATIVE("1-") + Directory(resolved, false)), "game root changed");
        gameRoot = Utf8(resolved);
        m_Locks.swap(pending.m_Locks);
        return;
    }
    throw std::runtime_error("unstable installation layout");
}

void Use::Release()
{
    for (size_t i = 0; i < m_Locks.size(); ++i) ReleaseLock(m_Locks[i]);
    Detach();
}

void Use::Detach()
{
    // Final quarantine deliberately leaves the handles owned by the process.
    m_Locks.erase(m_Locks.begin(), m_Locks.end());
    gameRoot.erase();
}
#undef NATIVE
} // namespace PlayerInstall
