#pragma once
// Independent installation protocol v1 peer, derived from the BML+ installer.
// Only the test installer uses this implementation. Player uses src/Installation.cpp.
#include <algorithm>
#include <filesystem>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace InstallerFixture {
namespace fs = std::filesystem;
using Path = fs::path;
using Lock = std::shared_ptr<void>;

inline std::string Identity(const Path &path) {
#ifdef _WIN32
  auto h = CreateFileW(
      path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
      nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
  if (h == INVALID_HANDLE_VALUE)
    throw std::runtime_error("cannot identify component directory");
  BY_HANDLE_FILE_INFORMATION i{};
  auto ok = GetFileInformationByHandle(h, &i);
  CloseHandle(h);
  if (!ok || (!i.nFileIndexLow && !i.nFileIndexHigh))
    throw std::runtime_error("no stable file identity");
  return std::to_string(i.dwVolumeSerialNumber) + "-" +
         std::to_string((uint64_t(i.nFileIndexHigh) << 32) | i.nFileIndexLow);
#else
  struct stat st {};
  if (stat(path.c_str(), &st))
    throw std::runtime_error("directory identity");
  return std::to_string(st.st_dev) + "-" + std::to_string(st.st_ino);
#endif
}
inline std::string Location(const Path &parent, const Path &name) {
  auto folded = name.native();
#ifdef _WIN32
  if (!CharUpperBuffW(folded.data(), DWORD(folded.size())))
    throw std::runtime_error("invalid component name");
#endif
  auto utf = Path(folded).generic_u8string();
  // False collisions can only serialize more operations. Records also bind the
  // exact name.
  uint64_t h = 14695981039346656037ULL;
  for (auto c : utf)
    h = (h ^ uint8_t(c)) * 1099511628211ULL;
  return Identity(parent) + "-" + std::to_string(h);
}
inline void Plain(const Path &p) {
  auto s = fs::symlink_status(p);
  if (fs::is_symlink(s))
    throw std::runtime_error("linked installation metadata");
#ifdef _WIN32
  if (fs::exists(s) &&
      (GetFileAttributesW(p.c_str()) & FILE_ATTRIBUTE_REPARSE_POINT))
    throw std::runtime_error("redirected installation metadata");
#endif
}
inline Lock Acquire(const Path &path, bool write) {
  auto dir = path.parent_path();
  Plain(dir.parent_path());
  Plain(dir);
  fs::create_directories(dir);
  Plain(path);
#ifdef _WIN32
  auto h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                       FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  if (h == INVALID_HANDLE_VALUE)
    throw std::runtime_error("installation lock unavailable");
  Lock held(h, [](void *p) { CloseHandle(p); });
  OVERLAPPED ov{};
  if (!LockFileEx(
          h, LOCKFILE_FAIL_IMMEDIATELY | (write ? LOCKFILE_EXCLUSIVE_LOCK : 0),
          0, 1, 0, &ov)) {
    if (GetLastError() == ERROR_LOCK_VIOLATION)
      return {};
    throw std::runtime_error("installation lock failed");
  }
#else
  int fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
  if (fd < 0)
    throw std::runtime_error("installation lock unavailable");
  Lock held(new int(fd), [](void *p) {
    int *f = static_cast<int *>(p);
    close(*f);
    delete f;
  });
  if (flock(fd, (write ? LOCK_EX : LOCK_SH) | LOCK_NB)) {
    if (errno == EWOULDBLOCK)
      return {};
    throw std::runtime_error("installation lock failed");
  }
#endif
  return held;
}
struct Use {
  std::vector<Lock> held;
  std::vector<Path> markers;
  explicit operator bool() const { return !held.empty(); }
};
struct Plan {
  std::map<std::string, Path> locks;
  std::vector<Path> missing;
  explicit Plan(const std::vector<Path> &components) {
    for (auto p : components) {
      if (!p.is_absolute())
        throw std::runtime_error("absolute component path required");
      p = p.lexically_normal();
      if (p.filename().empty())
        p = p.parent_path();
      const auto target = p;
      while (!fs::exists(p.parent_path())) {
        auto parent = p.parent_path();
        if (parent.empty() || parent == p)
          throw std::runtime_error("installation volume unavailable: " + p.string());
        p = parent;
      }
      auto parent = fs::canonical(p.parent_path());
      // If a parent is still missing, keep a lease on the whole unresolved
      // suffix as well as the next creatable directory. Later plans rediscover
      // these stable files even if another component has created that parent.
      // Scope the extra lock to this target, not its siblings or the volume.
      // A junction at the leaf resolves only after that component exists.
      // Collect both spellings so the physical path still sees reservations
      // taken when there was no directory identity to lock.
      auto addLocation = [&](const Path &base, const Path &leaf, Path suffix, bool missingParent) {
        auto anchor = base;
        for (;;) {
          const bool reserve = anchor == base && missingParent;
          auto metadata = anchor / ".ballance/locks";
          if (reserve || (anchor != base && fs::is_directory(metadata))) {
            auto key = "2-" + Location(anchor, suffix);
            auto file = metadata / (key + ".lock");
            if (reserve || fs::exists(file))
              locks.emplace(key, file);
          }
          if (anchor == anchor.root_path() || anchor.parent_path() == anchor)
            break;
          suffix = anchor.filename() / suffix;
          anchor = anchor.parent_path();
        }
        auto id = "0-" + Location(base, leaf);
        locks.emplace(id, base / ".ballance/locks" / (id + ".lock"));
      };
      addLocation(parent, p.filename(), target.lexically_relative(p.parent_path()), target != p);
      if (fs::exists(p)) {
        auto dir = fs::canonical(p);
        if (!fs::is_directory(dir))
          throw std::runtime_error("component must be a directory");
        if (dir != parent / p.filename() && !dir.filename().empty())
          addLocation(dir.parent_path(), dir.filename(), dir.filename(), false);
        auto physical = "1-" + Identity(dir);
        auto lock = dir / ".ballance/locks" / (physical + ".lock");
        auto pair = locks.emplace(physical, lock);
        if (!pair.second && pair.first->second != lock &&
            !fs::equivalent(
                pair.first->second.parent_path().parent_path().parent_path(),
                dir))
          throw std::runtime_error("ambiguous component");
      } else {
        Plain(p);
        missing.push_back(p);
      }
    }
  }
};
inline Use TryUse(const std::vector<Path> &paths, bool exclusive = false,
                  bool recovery = false) {
  if (paths.empty() || (recovery && !exclusive))
    throw std::runtime_error("invalid installation lock request");
  for (unsigned pass = 0; pass < 64; ++pass) {
    Plan plan(paths);
    Use use;
    for (auto &kv : plan.locks) {
      auto lock = Acquire(kv.second, exclusive);
      if (!lock)
        return {};
      use.held.push_back(lock);
      auto marker = kv.second;
      marker.replace_extension(".pending");
      use.markers.push_back(marker);
    }
    auto check = Plan(paths);
    if (check.locks != plan.locks || check.missing != plan.missing)
      continue;
    if (!recovery)
      for (auto &marker : use.markers) {
        Plain(marker);
        if (fs::exists(marker))
          throw std::runtime_error("unfinished installation transaction");
      }
    if (exclusive && !plan.missing.empty()) {
      for (auto &p : plan.missing)
        fs::create_directory(p);
      continue;
    }
    return use;
  }
  throw std::runtime_error("unstable installation layout");
}
} // namespace InstallerFixture
