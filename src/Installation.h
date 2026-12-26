#pragma once
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <stdexcept>
#include <string>
#include <vector>

namespace PlayerInstall {
class Use
{
public:
    Use() {}
    ~Use() { Release(); }
    void Acquire(const char *root, const std::vector<std::string> &components, bool utf8 = false);
    void Release();
    void Detach();
    operator bool() const { return !m_Locks.empty(); }
    std::string gameRoot;

private:
    Use(const Use &);
    Use &operator=(const Use &);
#ifdef _WIN32
    std::vector<HANDLE> m_Locks;
#else
    std::vector<int> m_Locks;
#endif
};
}
