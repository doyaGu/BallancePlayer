#ifndef PLAYER_UTF8PATH_H
#define PLAYER_UTF8PATH_H

#include <stdio.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "XBuffer.h"
#endif

// SDL paths are UTF-8 even when the Windows process uses a different code page.
#ifdef _WIN32
inline XBuffer<wchar_t> PlayerWidePath(const char *path)
{
    if (!path || !*path) return {};
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);
    if (!size) return {};
    XBuffer<wchar_t> result(size, L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, &result[0], size) != size)
        return {};
    return result;
}
#endif

inline FILE *OpenPlayerFile(const char *path, const char *mode)
{
#ifdef _WIN32
    const XBuffer<wchar_t> name = PlayerWidePath(path);
    return name.IsEmpty() ? nullptr : _wfopen(name.Data(), PlayerWidePath(mode).Data());
#else
    return fopen(path, mode);
#endif
}

#endif // PLAYER_UTF8PATH_H
