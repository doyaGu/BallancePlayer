#ifndef PLAYER_WINDOWSIZE_H
#define PLAYER_WINDOWSIZE_H

#include <SDL3/SDL.h>

// SDL sizes are in logical window units. CK render contexts use drawable pixels.
// Some window managers clamp the request, so always read back the result.
inline bool ApplyWindowSize(SDL_Window *window, int width, int height, int &actualWidth, int &actualHeight)
{
    if (!window || width <= 0 || height <= 0) return false;
    const bool applied = SDL_SetWindowSize(window, width, height) && SDL_SyncWindow(window);
    return SDL_GetWindowSize(window, &actualWidth, &actualHeight) && applied &&
           actualWidth == width && actualHeight == height;
}

// Use the desktop borderless mode. SDL may complete the switch later,
// so consumers read logical dimensions only after synchronizing.
inline bool ApplyBorderlessFullscreen(SDL_Window *window, bool enable)
{
    if (!window || (enable && !SDL_SetWindowFullscreenMode(window, nullptr))) return false;
    return SDL_SetWindowFullscreen(window, enable) && SDL_SyncWindow(window);
}

inline bool ReadBorderlessSize(SDL_Window *window, int &width, int &height)
{
    return window && (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) &&
           SDL_GetWindowSize(window, &width, &height) && width > 0 && height > 0;
}

#endif // PLAYER_WINDOWSIZE_H
