#ifndef PLAYER_INSTALLATION_H
#define PLAYER_INSTALLATION_H

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "XBuffer.h"
#include "XText.h"

class PlayerInstallation
{
public:
    PlayerInstallation() {}
    ~PlayerInstallation() { Release(); }
    void Acquire(const char *root, const XBuffer<XText> &components, bool utf8 = false);
    void Release();
    void Detach();
    operator bool() const { return !m_Locks.IsEmpty(); }
    XText gameRoot;

private:
    PlayerInstallation(const PlayerInstallation &);
    PlayerInstallation &operator=(const PlayerInstallation &);
#ifdef _WIN32
    XBuffer<HANDLE> m_Locks;
#else
    XBuffer<int> m_Locks;
#endif
};

#endif // PLAYER_INSTALLATION_H
