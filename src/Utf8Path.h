#ifndef PLAYER_UTF8PATH_H
#define PLAYER_UTF8PATH_H

#include <stdio.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <string>
#endif

// SDL paths are UTF-8 even when the Windows process uses a different code page.
namespace utf8path
{
#ifdef _WIN32
    inline std::wstring Wide(const char *path)
    {
        if (!path || !*path) return {};
        const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);
        if (!size) return {};
        std::wstring result(size, L'\0');
        if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, &result[0], size) != size)
            return {};
        result.resize(size - 1);
        return result;
    }
#endif

    inline FILE *Open(const char *path, const char *mode)
    {
#ifdef _WIN32
        const auto name = Wide(path);
        return name.empty() ? nullptr : _wfopen(name.c_str(), Wide(mode).c_str());
#else
        return fopen(path, mode);
#endif
    }
}

#endif // PLAYER_UTF8PATH_H
