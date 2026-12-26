#include "HostApi.h"
#include <thread>
#include <cstdlib>
#ifndef _WIN32
#include <unistd.h>
#endif
#include "CKAll.h"
namespace PlayerLifecycle {
static struct Responsibility {
    void *owner;
    bp_int32_t (BP_CDECL *step)(void *);
    void (BP_CDECL *notify)(void *);
    std::thread::id main;
    bool exiting;
    bool waiting;
} state = {};
static bool quarantined = false;
bool CanStart() { return !quarantined; }
static bp_int32_t BP_CDECL Register(void *owner, bp_int32_t (BP_CDECL *step)(void *),
                                    void (BP_CDECL *notify)(void *));
static bp_int32_t BP_CDECL Complete(void *owner)
{
    if (!owner || state.owner != owner) return BP_ERROR_INVALID_ARGUMENT;
    if (state.main != std::this_thread::get_id()) return BP_ERROR_WRONG_THREAD;
    state = {};
    return BP_OK;
}
void ResetForStartup(CKContext *context)
{
    // A new world can reuse the same cleanup registration and complete its
    // first step synchronously. Do not depend on observing a BUSY result.
    context->Reset();
    state.waiting = true;
}
bool Ready(CKTimeManager *clock)
{
    if (quarantined || state.exiting) return false;
    if (!state.owner) return true;
    const auto result = state.step(state.owner);
    if (quarantined || state.exiting) return false;
    if (result != BP_OK)
    {
        state.waiting = true;
        return false;
    }
    // ResetChronos only controls the frame limiters. Rebase the game clock
    // exactly once on admission, including after an engine reset. Do not
    // replay CKContext::Play or disturb a paused game or accumulated play time.
    if (state.waiting && clock && !clock->IsPaused())
        clock->OnCKPlay();
    state.waiting = false;
    return true;
}
void Exit()
{
    if (state.owner && !state.exiting) {
        state.exiting = true;
        state.notify(state.owner);
    }
}
void ReleaseInstallation(PlayerInstall::Use &use)
{
    if (!state.owner) { use.Release(); return; }
    // Never call into a module after CKShutdown. Keep every lease until process exit.
    quarantined = true;
    // Deliberate process lifetime. A graphics fallback must not restart CK.
    use.Detach();
    state = {};
}
}

#include <PlayerBuildConfig.h>
#include <SDL3/SDL.h>
#include <cstring>

PlayerHost::Session &PlayerHost::Active() {
  static Session session;
  return session;
}

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

std::string PlayerHost::ExecutablePath() {
#ifdef _WIN32
  std::wstring path(32768, L'\0');
  auto n = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
  if (!n || n >= path.size())
    throw std::runtime_error("cannot locate Player executable");
  const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path.data(), n,
                                        nullptr, 0, nullptr, nullptr);
  if (!count) throw std::runtime_error("invalid executable path");
  std::string bytes(count, 0);
  if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path.data(), n, bytes.data(),
                          count, nullptr, nullptr) != count)
    throw std::runtime_error("cannot convert executable path");
  return bytes;
#elif defined(__APPLE__)
  uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::vector<char> path(size);
  if (_NSGetExecutablePath(path.data(), &size))
    throw std::runtime_error("cannot locate Player executable");
  char *resolved = realpath(path.data(), nullptr);
#else
  char *resolved = realpath("/proc/self/exe", nullptr);
#endif
#ifndef _WIN32
  if (!resolved) throw std::runtime_error("cannot locate Player executable");
  std::string result(resolved);
  free(resolved);
  return result;
#endif
}

namespace {
#if defined(_M_ARM64) || defined(__aarch64__)
#define BP_ARCH "arm64"
#elif defined(_WIN64) || defined(__x86_64__)
#define BP_ARCH "x64"
#else
#define BP_ARCH "x86"
#endif

#ifdef _WIN32
#define BP_OS "windows"
#pragma section(".bphost", read)
__declspec(allocate(".bphost"))
#elif defined(__APPLE__)
#define BP_OS "macos"
__attribute__((section("__DATA,.bphost"), used))
#else
#define BP_OS "linux"
__attribute__((section(".bphost"), used))
#endif
const char descriptor[] =
    "{\"schemaVersion\":1,\"hostId\":\"player\",\"version\":\"" PLAYER_VERSION
    "\",\"runtime\":\"sdl\",\"os\":\"" BP_OS "\",\"arch\":\"" BP_ARCH "\","
    "\"hostApi\":{\"major\":1,\"minor\":0},\"capabilities\":{"
    "\"installationLock\":1,\"startupBarrier\":1,\"cleanup\":1,\"normalExit\":1}}";
const char *BP_CDECL Capabilities() { return descriptor; }
bp_int32_t BP_CDECL Locked() {
  if (!SDL_IsMainThread())
    return BP_ERROR_WRONG_THREAD;
  return PlayerHost::Active().installation ? 1 : 0;
}
} // namespace

namespace
{
    struct ChoiceDef
    {
        bp_int32_t value;
        const char *key;
        const char *label;
    };

    struct CategoryDef
    {
        const char *id;
        const char *label;
        const char *description;
    };

    struct SettingDef
    {
        CGameConfig::FieldIndex fieldIndex;
        bp_uint32_t categoryIndex;
        const char *section;
        const char *key;
        const char *label;
        const char *description;
        BP_ValueType type;
        BP_SettingSemantic semantic;
        bp_uint32_t flags;
        bp_int32_t defaultValue;
        bp_int32_t minIntValue;
        bp_int32_t maxIntValue;
        const ChoiceDef *choices;
        bp_uint32_t choiceCount;
    };

    static const ChoiceDef g_LogModeChoices[] = {
        { eLogAppend,    "append",    "Append" },
        { eLogOverwrite, "overwrite", "Overwrite" },
    };

    static const ChoiceDef g_BppChoices[] = {
        { 16, "16", "16-bit" },
        { 32, "32", "32-bit" },
    };

    static const ChoiceDef g_LanguageChoices[] = {
        { 0, "de", "German" },
        { 1, "en", "English" },
        { 2, "es", "Spanish" },
        { 3, "it", "Italian" },
        { 4, "fr", "French" },
    };

    static const CategoryDef g_Categories[] = {
        { "Startup",  "Startup",  "Startup and logging options." },
        { "Graphics", "Graphics", "Render driver, resolution, color depth, and fullscreen mode." },
        { "Window",   "Window",   "Window style, position, cursor clipping, and focus behavior." },
        { "Game",     "Game",     "Game language, script hotfixes, and gameplay launch options." },
    };

    static const bp_uint32_t g_CategoryCount =
        static_cast<bp_uint32_t>(sizeof(g_Categories) / sizeof(g_Categories[0]));

    static const SettingDef g_Settings[] = {
        // Startup (0)
        {
            CGameConfig::eField_logMode, 0, "Startup", "LogMode", "Log Mode",
            "Choose whether Player.log is appended to or overwritten on startup.",
            BP_VALUE_INT, BP_SEMANTIC_CHOICE, BP_SETTING_REQUIRES_RESTART,
            1, 0, 1, g_LogModeChoices, 2
        },
        {
            CGameConfig::eField_verbose, 0, "Startup", "Verbose", "Verbose Logging",
            "Write more detailed diagnostic information to the log file.",
            BP_VALUE_BOOL, BP_SEMANTIC_DEFAULT, BP_SETTING_LIVE_APPLY,
            0, 0, 1, NULL, 0
        },
        {
            CGameConfig::eField_manualSetup, 0, "Startup", "ManualSetup", "Manual Setup Dialog",
            "Show the graphics setup dialog on next startup (auto-resets after launch).",
            BP_VALUE_BOOL, BP_SEMANTIC_DEFAULT, BP_SETTING_REQUIRES_RESTART | BP_SETTING_ONE_SHOT,
            0, 0, 1, NULL, 0
        },

        // Graphics (1)
        {
            CGameConfig::eField_driver, 1, "Graphics", "Driver", "Render Driver",
            "Select the Virtools render driver index to use.",
            BP_VALUE_INT, BP_SEMANTIC_DISPLAY_COUPLED,
            BP_SETTING_REQUIRES_RESTART | BP_SETTING_DISPLAY_COUPLED,
            0, 0, 0, NULL, 0
        },
        {
            CGameConfig::eField_bpp, 1, "Graphics", "BitsPerPixel", "Color Depth (BPP)",
            "Select the display color depth for fullscreen modes.",
            BP_VALUE_INT, BP_SEMANTIC_CHOICE,
            BP_SETTING_LIVE_APPLY | BP_SETTING_DEFERRED_APPLY | BP_SETTING_DISPLAY_COUPLED,
            PLAYER_DEFAULT_BPP, 16, 32, g_BppChoices, 2
        },
        {
            CGameConfig::eField_width, 1, "Graphics", "Width", "Width",
            "Set the requested window width in SDL logical units.",
            BP_VALUE_INT, BP_SEMANTIC_DISPLAY_COUPLED,
            BP_SETTING_LIVE_APPLY | BP_SETTING_DEFERRED_APPLY | BP_SETTING_DISPLAY_COUPLED,
            PLAYER_DEFAULT_WIDTH, 0, 0, NULL, 0
        },
        {
            CGameConfig::eField_height, 1, "Graphics", "Height", "Height",
            "Set the requested window height in SDL logical units.",
            BP_VALUE_INT, BP_SEMANTIC_DISPLAY_COUPLED,
            BP_SETTING_LIVE_APPLY | BP_SETTING_DEFERRED_APPLY | BP_SETTING_DISPLAY_COUPLED,
            PLAYER_DEFAULT_HEIGHT, 0, 0, NULL, 0
        },
        {
            CGameConfig::eField_fullscreen, 1, "Graphics", "FullScreen", "Fullscreen",
            "Run the game in fullscreen instead of windowed mode.",
            BP_VALUE_BOOL, BP_SEMANTIC_DISPLAY_COUPLED,
            BP_SETTING_LIVE_APPLY | BP_SETTING_DEFERRED_APPLY | BP_SETTING_DISPLAY_COUPLED,
            0, 0, 1, NULL, 0
        },

        // Window (2)
        {
            CGameConfig::eField_childWindowRendering, 2, "Window", "ChildWindowRendering", "Render in Child Window",
            "Render through the child window path used by embedded windows.",
            BP_VALUE_BOOL, BP_SEMANTIC_DEFAULT, BP_SETTING_REQUIRES_RESTART,
            0, 0, 1, NULL, 0
        },
        {
            CGameConfig::eField_borderless, 2, "Window", "Borderless", "Borderless Window",
            "Remove the normal window border when running windowed.",
            BP_VALUE_BOOL, BP_SEMANTIC_DEFAULT, BP_SETTING_LIVE_APPLY | BP_SETTING_DEFERRED_APPLY,
            0, 0, 1, NULL, 0
        },
        {
            CGameConfig::eField_clipCursor, 2, "Window", "ClipCursor", "Clip Cursor to Window",
            "Keep the mouse cursor inside the game window.",
            BP_VALUE_BOOL, BP_SEMANTIC_DEFAULT, BP_SETTING_LIVE_APPLY | BP_SETTING_DEFERRED_APPLY,
            0, 0, 1, NULL, 0
        },
        {
            CGameConfig::eField_alwaysHandleInput, 2, "Window", "AlwaysHandleInput", "Always Handle Input",
            "Continue processing input while the game window is not focused.",
            BP_VALUE_BOOL, BP_SEMANTIC_DEFAULT, BP_SETTING_LIVE_APPLY,
            0, 0, 1, NULL, 0
        },
        {
            CGameConfig::eField_posX, 2, "Window", "X", "Window Position X",
            "Set the window X position in screen pixels (2147483647 centers the window).",
            BP_VALUE_INT, BP_SEMANTIC_WINDOW_COORD, BP_SETTING_LIVE_APPLY | BP_SETTING_DEFERRED_APPLY,
            BP_WINDOW_COORD_AUTO, 0, 0, NULL, 0
        },
        {
            CGameConfig::eField_posY, 2, "Window", "Y", "Window Position Y",
            "Set the window Y position in screen pixels (2147483647 centers the window).",
            BP_VALUE_INT, BP_SEMANTIC_WINDOW_COORD, BP_SETTING_LIVE_APPLY | BP_SETTING_DEFERRED_APPLY,
            BP_WINDOW_COORD_AUTO, 0, 0, NULL, 0
        },

        // Game (3)
        {
            CGameConfig::eField_langId, 3, "Game", "Language", "Game Language",
            "Choose the game language ID written to Player.ini.",
            BP_VALUE_INT, BP_SEMANTIC_CHOICE, BP_SETTING_REQUIRES_RESTART,
            1, 0, 4, g_LanguageChoices, 5
        },
        {
            CGameConfig::eField_skipOpening, 3, "Game", "SkipOpening", "Skip Opening Animation",
            "Skip the opening animation when the game starts.",
            BP_VALUE_BOOL, BP_SEMANTIC_DEFAULT, BP_SETTING_REQUIRES_RESTART,
            0, 0, 1, NULL, 0
        },
        {
            CGameConfig::eField_applyHotfix, 3, "Game", "ApplyHotfix", "Apply Script Hotfixes",
            "Apply built-in script fixes before gameplay starts.",
            BP_VALUE_BOOL, BP_SEMANTIC_DEFAULT, BP_SETTING_REQUIRES_RESTART,
            1, 0, 1, NULL, 0
        },
        {
            CGameConfig::eField_unlockFramerate, 3, "Game", "UnlockFramerate", "Unlock Framerate",
            "Remove the original frame-rate cap.",
            BP_VALUE_BOOL, BP_SEMANTIC_DEFAULT, BP_SETTING_REQUIRES_RESTART,
            0, 0, 1, NULL, 0
        },
        {
            CGameConfig::eField_unlockWidescreen, 3, "Game", "UnlockWidescreen", "Unlock Widescreen",
            "Allow non-4:3 display modes in the native graphics menu.",
            BP_VALUE_BOOL, BP_SEMANTIC_DEFAULT, BP_SETTING_REQUIRES_RESTART,
            0, 0, 1, NULL, 0
        },
        {
            CGameConfig::eField_unlockHighResolution, 3, "Game", "UnlockHighResolution", "Unlock High Resolution",
            "Allow resolutions wider than 1600 pixels in the native graphics menu.",
            BP_VALUE_BOOL, BP_SEMANTIC_DEFAULT, BP_SETTING_REQUIRES_RESTART,
            0, 0, 1, NULL, 0
        },
        {
            CGameConfig::eField_debug, 3, "Game", "Debug", "Debug Mode",
            "Enable Ballance's in-game debug mode.",
            BP_VALUE_BOOL, BP_SEMANTIC_DEFAULT, BP_SETTING_REQUIRES_RESTART,
            0, 0, 1, NULL, 0
        },
        {
            CGameConfig::eField_rookie, 3, "Game", "Rookie", "Rookie Mode",
            "Enable Ballance's in-game rookie mode.",
            BP_VALUE_BOOL, BP_SEMANTIC_DEFAULT, BP_SETTING_REQUIRES_RESTART,
            0, 0, 1, NULL, 0
        },
        {
            CGameConfig::eField_fixLifeHud, 3, "Game", "FixLifeHud", "Fix life HUD position",
            "Correct the position of the life counter.",
            BP_VALUE_BOOL, BP_SEMANTIC_DEFAULT, BP_SETTING_REQUIRES_RESTART,
            1, 0, 1, NULL, 0
        },
        {
            CGameConfig::eField_widescreen, 1, "Graphics", "Widescreen", "Widescreen",
            "Allow widescreen window sizes.",
            BP_VALUE_BOOL, BP_SEMANTIC_DEFAULT, BP_SETTING_REQUIRES_RESTART,
            0, 0, 1, NULL, 0
        },
    };

    static const bp_uint32_t g_SettingCount =
        static_cast<bp_uint32_t>(sizeof(g_Settings) / sizeof(g_Settings[0]));

    static BP_SettingValue MakeBoolValue(bool v)
    {
        BP_SettingValue out;
        memset(&out, 0, sizeof(out));
        out.Type = BP_VALUE_BOOL;
        out.Data.BoolValue = v ? 1 : 0;
        return out;
    }

    static BP_SettingValue MakeIntValue(int v)
    {
        BP_SettingValue out;
        memset(&out, 0, sizeof(out));
        out.Type = BP_VALUE_INT;
        out.Data.IntValue = static_cast<bp_int32_t>(v);
        return out;
    }

    static bool ValuesEqual(const BP_SettingValue &lhs, const BP_SettingValue &rhs)
    {
        if (lhs.Type != rhs.Type)
            return false;
        if (lhs.Type == BP_VALUE_BOOL)
            return (lhs.Data.BoolValue != 0) == (rhs.Data.BoolValue != 0);
        if (lhs.Type == BP_VALUE_INT)
            return lhs.Data.IntValue == rhs.Data.IntValue;
        return true;
    }

    static BP_SettingValue ReadFieldFromConfig(const CGameConfig &config, CGameConfig::FieldIndex fieldIndex)
    {
        switch (fieldIndex)
        {
#define X_BOOL(sec,key,member,def,cliLong,cliShort,cliValue) \
        case CGameConfig::eField_##member: return MakeBoolValue(config.member);
#define X_INT(sec,key,member,def,cliLong,cliShort) \
        case CGameConfig::eField_##member: return MakeIntValue(config.member);
#define X_STRING(...)
            GAMECONFIG_FIELDS
#undef X_STRING
#undef X_BOOL
#undef X_INT
        default:
            break;
        }
        BP_SettingValue none;
        memset(&none, 0, sizeof(none));
        none.Type = BP_VALUE_NONE;
        return none;
    }

    static bool WriteFieldToConfig(CGameConfig &config, CGameConfig::FieldIndex fieldIndex, const BP_SettingValue &val)
    {
        switch (fieldIndex)
        {
#define X_BOOL(sec,key,member,def,cliLong,cliShort,cliValue) \
        case CGameConfig::eField_##member: \
            if (val.Type != BP_VALUE_BOOL) return false; \
            config.member = (val.Data.BoolValue != 0); \
            return true;
#define X_INT(sec,key,member,def,cliLong,cliShort) \
        case CGameConfig::eField_##member: \
            if (val.Type != BP_VALUE_INT) return false; \
            config.member = static_cast<int>(val.Data.IntValue); \
            return true;
#define X_STRING(...)
            GAMECONFIG_FIELDS
#undef X_STRING
#undef X_BOOL
#undef X_INT
        default:
            return false;
        }
    }

    static void CopyFixedUtf8(char *dest, size_t destSize, size_t *outLen, const std::string &utf8)
    {
        if (outLen)
            *outLen = utf8.size();
        if (!dest || destSize == 0)
            return;
        size_t copyLen = utf8.size();
        if (copyLen >= destSize)
            copyLen = destSize - 1;
        if (copyLen > 0)
            memcpy(dest, utf8.c_str(), copyLen);
        dest[copyLen] = '\0';
    }

    static bool IsValidChoice(const SettingDef &def, bp_int32_t value)
    {
        if (!def.choices || def.choiceCount == 0)
            return true;
        for (bp_uint32_t i = 0; i < def.choiceCount; ++i)
        {
            if (def.choices[i].value == value)
                return true;
        }
        return false;
    }

    static bool IsDisplayCoupledField(CGameConfig::FieldIndex fieldIndex)
    {
        return fieldIndex == CGameConfig::eField_driver ||
               fieldIndex == CGameConfig::eField_width ||
               fieldIndex == CGameConfig::eField_height ||
               fieldIndex == CGameConfig::eField_bpp;
    }

    static bp_int32_t CopyPathUtf8(const std::string &utf8, char *buffer, size_t capacity, size_t *outRequiredLength)
    {
        if (!buffer)
        {
            if (capacity > 0 || !outRequiredLength)
                return BP_ERROR_INVALID_ARGUMENT;
            *outRequiredLength = utf8.size();
            return BP_OK;
        }

        if (outRequiredLength)
            *outRequiredLength = utf8.size();

        if (capacity == 0)
            return BP_ERROR_BUFFER_TOO_SMALL;

        if (utf8.size() >= capacity)
        {
            if (capacity > 1)
                memcpy(buffer, utf8.c_str(), capacity - 1);
            buffer[capacity - 1] = '\0';
            return BP_ERROR_BUFFER_TOO_SMALL;
        }

        if (!utf8.empty())
            memcpy(buffer, utf8.c_str(), utf8.size());
        buffer[utf8.size()] = '\0';
        return BP_OK;
    }

    // Static C thunks routing to the active PlayerHostService instance
    static bp_int32_t BP_CDECL Thunk_GetHostInfo(BP_HostInfo *outInfo)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetHostInfo(outInfo) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_GetPath(BP_PathKind kind, char *buffer, size_t capacity, size_t *outRequiredLength)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetPath(kind, buffer, capacity, outRequiredLength) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_GetRestartState(BP_RestartState *outState)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetRestartState(outState) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_RequestRestart(const BP_RestartRequest *request)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->RequestRestart(request) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_GetRevisions(BP_ConfigRevisions *outRevisions)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetRevisions(outRevisions) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_GetCategoryCount(bp_uint32_t *outCount)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetCategoryCount(outCount) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_GetCategoryInfo(bp_uint32_t categoryIndex, BP_CategoryInfo *outInfo)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetCategoryInfo(categoryIndex, outInfo) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_GetSettingCount(bp_uint32_t *outCount)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetSettingCount(outCount) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_GetSettingSchema(bp_uint32_t settingIndex, BP_SettingSchema *outSchema)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetSettingSchema(settingIndex, outSchema) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_FindSetting(const char *section, const char *key, bp_uint32_t *outSettingIndex)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->FindSetting(section, key, outSettingIndex) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_GetChoiceInfo(bp_uint32_t settingIndex, bp_uint32_t choiceIndex, BP_SettingChoice *outChoice)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetChoiceInfo(settingIndex, choiceIndex, outChoice) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_GetSettingState(bp_uint32_t settingIndex, BP_SettingState *outState)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetSettingState(settingIndex, outState) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_ApplyEdits(const BP_ConfigApplyRequest *request, BP_ConfigApplyResult *outResult)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->ApplyEdits(request, outResult) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_Save(void)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->Save() : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_ResetDefaults(const char *section, bp_uint32_t applyFlags, BP_ConfigApplyResult *outResult)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->ResetDefaults(section, applyFlags, outResult) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_GetDisplayRevision(bp_uint64_t *outRevision)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetDisplayRevision(outRevision) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_GetDisplayState(BP_DisplayState *outState)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetDisplayState(outState) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_GetDriverCount(bp_uint32_t *outCount)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetDriverCount(outCount) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_GetDriverInfo(bp_int32_t driverIndex, BP_DriverInfo *outInfo)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetDriverInfo(driverIndex, outInfo) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_GetDisplayModeCount(bp_int32_t driverIndex, BP_DisplayModeFilter filter, bp_uint32_t *outCount)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetDisplayModeCount(driverIndex, filter, outCount) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_GetDisplayModeInfo(bp_int32_t driverIndex, bp_uint32_t modeIndex,
                                                        BP_DisplayModeFilter filter, BP_DisplayModeInfo *outInfo)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->GetDisplayModeInfo(driverIndex, modeIndex, filter, outInfo) : BP_ERROR_NOT_READY;
    }

    static bp_int32_t BP_CDECL Thunk_ApplyDisplay(const BP_DisplayApplyRequest *request, BP_DisplayApplyResult *outResult)
    {
        PlayerHostService *svc = PlayerHostService::GetActive();
        return svc ? svc->ApplyDisplay(request, outResult) : BP_ERROR_NOT_READY;
    }

    static const BP_HostInterface g_HostInterface = {
        BP_IFACE_HEADER(BP_HostInterface, BP_HOST_INTERFACE_ID, BP_HOST_INTERFACE_MAJOR, BP_HOST_INTERFACE_MINOR),
        Thunk_GetHostInfo,
        Thunk_GetPath,
        Thunk_GetRestartState,
        Thunk_RequestRestart,
        Capabilities,
        Locked, PlayerLifecycle::Register, PlayerLifecycle::Complete,
    };

    static const BP_ConfigInterface g_ConfigInterface = {
        BP_IFACE_HEADER(BP_ConfigInterface, BP_CONFIG_INTERFACE_ID, BP_CONFIG_INTERFACE_MAJOR, BP_CONFIG_INTERFACE_MINOR),
        Thunk_GetRevisions,
        Thunk_GetCategoryCount,
        Thunk_GetCategoryInfo,
        Thunk_GetSettingCount,
        Thunk_GetSettingSchema,
        Thunk_FindSetting,
        Thunk_GetChoiceInfo,
        Thunk_GetSettingState,
        Thunk_ApplyEdits,
        Thunk_Save,
        Thunk_ResetDefaults,
    };

    static const BP_DisplayInterface g_DisplayInterface = {
        BP_IFACE_HEADER(BP_DisplayInterface, BP_DISPLAY_INTERFACE_ID, BP_DISPLAY_INTERFACE_MAJOR, BP_DISPLAY_INTERFACE_MINOR),
        Thunk_GetDisplayRevision,
        Thunk_GetDisplayState,
        Thunk_GetDriverCount,
        Thunk_GetDriverInfo,
        Thunk_GetDisplayModeCount,
        Thunk_GetDisplayModeInfo,
        Thunk_ApplyDisplay,
    };
} // namespace

static PlayerHostService *g_ActiveService = NULL;

PlayerHostService::PlayerHostService()
    : m_Runtime(NULL),
      m_MainThreadId(0),
      m_ShuttingDown(false),
      m_HasStartupConfig(false),
      m_ActiveDriver(0),
      m_SchemaRevision(1),
      m_ConfigValueRevision(1),
      m_DisplayRevision(1),
      m_LastDisplayApplyStatus(BP_OK)
{
    for (int i = 0; i < CGameConfig::eFieldCount; ++i)
        m_CliOverridden[i] = false;
}

PlayerHostService::~PlayerHostService()
{
    UnregisterActive();
}

void PlayerHostService::Attach(IPlayerHostRuntime *runtime, const bool *cliOverridden, size_t flagCount)
{
    m_Runtime = runtime;
    m_Drivers = DriverMap{};
    m_FullscreenMode = {};
    m_WindowBeforeFullscreen = {};
    m_ShuttingDown = false;
    m_HasStartupConfig = false;
    m_LastDisplayApplyStatus = BP_OK;
    m_LastDisplayApplyMessage.erase();
    ClearPendingActions();

    for (int i = 0; i < CGameConfig::eFieldCount; ++i)
    {
        if (cliOverridden && static_cast<size_t>(i) < flagCount)
            m_CliOverridden[i] = cliOverridden[i];
        else
            m_CliOverridden[i] = false;
    }

    if (m_Runtime)
    {
        m_StartupConfig = m_Runtime->GetRuntimeConfig();
        m_ActiveDriver = m_StartupConfig.driver;
        m_HasStartupConfig = true;
    }
}

void PlayerHostService::CaptureStartupConfig(const CGameConfig &startupConfig)
{
    m_StartupConfig = startupConfig;
    m_ActiveDriver = startupConfig.driver;
    RefreshFullscreenMode();
    if (m_FullscreenMode.width)
    {
        m_StartupConfig.width = m_FullscreenMode.width;
        m_StartupConfig.height = m_FullscreenMode.height;
        m_StartupConfig.screenMode = m_FullscreenMode.nativeModeIndex;
        m_StartupConfig.bpp = m_FullscreenMode.bpp;
    }
    m_HasStartupConfig = true;
    ++m_ConfigValueRevision;
}

void PlayerHostService::RegisterActive()
{
    m_MainThreadId = static_cast<bp_uint32_t>(SDL_GetCurrentThreadID());
    m_ShuttingDown = false;
    g_ActiveService = this;
}

void PlayerHostService::BeginShutdown()
{
    m_ShuttingDown = true;
    ClearPendingActions();
}

void PlayerHostService::UnregisterActive()
{
    ClearPendingActions();
    if (g_ActiveService == this)
        g_ActiveService = NULL;
    m_Runtime = NULL;
}

bool PlayerHostService::IsRegistered() const
{
    return g_ActiveService == this && m_Runtime != NULL;
}

PlayerHostService *PlayerHostService::GetActive()
{
    return g_ActiveService;
}

// Borderless SDL uses desktop dimensions even when the windowed selection
// is a valid native mode. Keep the measured mode separate so neither CK's
// restore path nor a later save inherits the desktop size.
bool PlayerHostService::RefreshFullscreenMode()
{
    PlayerDisplayModeEntry current{};
    int width, height;
    if (m_Runtime && m_Runtime->IsRenderFullscreen() && m_Runtime->GetFullscreenSize(width, height))
    {
        CGameConfig measured = m_Runtime->GetRuntimeConfig();
        measured.fullscreen = true;
        measured.width = width;
        measured.height = height;
        if (!m_Runtime->ResolveMode(measured, m_ActiveDriver, current))
            current = {-1, width, height, measured.bpp, 0};
    }
    const auto &previous = m_FullscreenMode;
    const bool changed = current.width != previous.width || current.height != previous.height ||
                         current.bpp != previous.bpp || current.nativeModeIndex != previous.nativeModeIndex ||
                         current.refreshRate != previous.refreshRate;
    m_FullscreenMode = current;
    return changed;
}

PlayerDisplayModeEntry PlayerHostService::ActiveMode() const
{
    if (m_FullscreenMode.width) return m_FullscreenMode;
    const auto &live = m_Runtime->GetRuntimeConfig();
    return {live.screenMode, live.width, live.height, live.bpp, 0};
}

void PlayerHostService::WindowResized(int width, int height)
{
    if (!m_Runtime || width <= 0 || height <= 0) return;
    if (m_Runtime->IsRenderFullscreen())
    {
        if (RefreshFullscreenMode())
        {
            ++m_DisplayRevision;
            ++m_ConfigValueRevision;
        }
        return;
    }
    auto &cfg = m_Runtime->GetRuntimeConfig();
    if (cfg.width == width && cfg.height == height) return;
    cfg.width = width;
    cfg.height = height;
    PlayerDisplayModeEntry native{};
    if (SelectWindowMode(cfg, native))
    {
        cfg.screenMode = native.nativeModeIndex;
        cfg.bpp = native.bpp;
    }
    else
        cfg.screenMode = -1;
    NotifyDisplayChanged(true);
}

void PlayerHostService::NotifyConfigChanged()
{
    ++m_ConfigValueRevision;
}

void PlayerHostService::NotifyDisplayChanged(bool configAlsoChanged)
{
    if (m_Runtime && m_Runtime->IsRenderFullscreen())
        m_ActiveDriver = m_Runtime->GetRuntimeConfig().driver;
    if (RefreshFullscreenMode()) configAlsoChanged = true;
    ++m_DisplayRevision;
    if (configAlsoChanged)
        ++m_ConfigValueRevision;
}

// Only supersede the affected fields, and only after validation and a
// successful save. An unrelated edit must not cancel a pending transition.
void PlayerHostService::SupersedeDisplay(bool mode, bool fullscreen)
{
    if (mode)
    {
        ++m_ModeRevision;
        m_Pending.changeMode = false;
    }
    if (fullscreen)
    {
        ++m_FullscreenRevision;
        m_Pending.changeFullscreen = false;
    }
    m_Pending.hasDisplay = m_Pending.changeMode || m_Pending.changeFullscreen;
}

// ApplyEdits and ApplyDisplay replace the same field groups, including
// save-only changes. Only the active driver can resize an existing window.
bool PlayerHostService::QueueDisplay(const CGameConfig &target, int driver, bool live,
                                     bool mode, bool fullscreen)
{
    if (!mode && !fullscreen) return false;
    SupersedeDisplay(mode, fullscreen);
    if (!live) return false;

    if (mode && driver == m_ActiveDriver)
    {
        m_Pending.changeMode = true;
        m_Pending.driver = driver;
        m_Pending.width = target.width;
        m_Pending.height = target.height;
        m_Pending.bpp = target.bpp;
        m_CliOverridden[CGameConfig::eField_driver] = false;
        m_CliOverridden[CGameConfig::eField_width] = false;
        m_CliOverridden[CGameConfig::eField_height] = false;
        m_CliOverridden[CGameConfig::eField_bpp] = false;
    }
    if (fullscreen)
    {
        m_Pending.changeFullscreen = true;
        m_Pending.fullscreen = target.fullscreen;
        m_CliOverridden[CGameConfig::eField_fullscreen] = false;
    }
    m_Pending.hasDisplay = m_Pending.changeMode || m_Pending.changeFullscreen;
    return m_Pending.hasDisplay;
}

void PlayerHostService::ClearPendingActions()
{
    m_Pending = PendingActions();
}

bp_int32_t PlayerHostService::ValidateCall() const
{
    if (!m_Runtime)
        return BP_ERROR_NOT_READY;
    if (m_MainThreadId != 0 && static_cast<bp_uint32_t>(SDL_GetCurrentThreadID()) != m_MainThreadId)
        return BP_ERROR_WRONG_THREAD;
    return BP_OK;
}

int PlayerHostService::PersistentDriver() const
{
    return m_Drivers.Resolve(m_Runtime->GetPersistentConfig(), m_ActiveDriver);
}

bool PlayerHostService::IsSettingRestartPending(bp_uint32_t settingIndex) const
{
    if (!m_Runtime || !m_HasStartupConfig || settingIndex >= g_SettingCount)
        return false;

    const SettingDef &def = g_Settings[settingIndex];
    const CGameConfig &persistent = m_Runtime->GetPersistentConfig();

    if (def.fieldIndex == CGameConfig::eField_driver)
        return PersistentDriver() != m_ActiveDriver;

    if (def.fieldIndex == CGameConfig::eField_bpp)
    {
        PlayerDisplayModeEntry mode{};
        const int depth = m_Runtime->ResolveMode(persistent, PersistentDriver(), mode)
            ? mode.bpp : persistent.bpp;
        return depth != m_StartupConfig.bpp;
    }

    if ((def.flags & BP_SETTING_REQUIRES_RESTART) == 0)
        return false;

    BP_SettingValue persistentVal = ReadFieldFromConfig(persistent, def.fieldIndex);
    BP_SettingValue startupVal = ReadFieldFromConfig(m_StartupConfig, def.fieldIndex);
    return !ValuesEqual(persistentVal, startupVal);
}

bool PlayerHostService::IsSettingDeferredPending(bp_uint32_t settingIndex) const
{
    if (settingIndex >= g_SettingCount)
        return false;
    switch (g_Settings[settingIndex].fieldIndex)
    {
    case CGameConfig::eField_driver:
    case CGameConfig::eField_width:
    case CGameConfig::eField_height:
    case CGameConfig::eField_bpp:
        return m_Pending.hasDisplay && m_Pending.changeMode;
    case CGameConfig::eField_fullscreen:
        return m_Pending.hasDisplay && m_Pending.changeFullscreen;
    case CGameConfig::eField_borderless:
        return m_Pending.hasWindowStyle;
    case CGameConfig::eField_clipCursor:
        return m_Pending.hasClipCursor;
    case CGameConfig::eField_posX:
    case CGameConfig::eField_posY:
        return m_Pending.hasWindowPos;
    default:
        return false;
    }
}

bp_uint32_t PlayerHostService::CountRestartPendingSettings() const
{
    bp_uint32_t count = 0;
    for (bp_uint32_t i = 0; i < g_SettingCount; ++i)
    {
        if (IsSettingRestartPending(i))
            ++count;
    }
    return count;
}

// One selector for startup, config edits and display requests. A custom
// window borrows only the desktop selection and its resolved color depth.
bool IPlayerHostRuntime::ResolveMode(const CGameConfig &cfg, int driver, PlayerDisplayModeEntry &out,
                                     bool nativeSize) const
{
    if (cfg.width <= 0 || cfg.height <= 0 || (cfg.bpp != 16 && cfg.bpp != 32))
        return false;
    std::vector<PlayerDisplayModeEntry> modes;
    if (!GetRawDisplayModes(driver, modes)) return false;
    const auto select = [&](int width, int height) {
        const PlayerDisplayModeEntry *best = nullptr;
        for (const auto &mode : modes)
        {
            if (mode.width != width || mode.height != height ||
                (mode.bpp != 16 && mode.bpp != 32))
                continue;
            if (!best || (mode.bpp == cfg.bpp && best->bpp != cfg.bpp) ||
                (mode.bpp == best->bpp && mode.refreshRate > best->refreshRate))
                best = &mode;
        }
        if (!best) return false;
        out = *best;
        if (!nativeSize)
        {
            out.width = cfg.width;
            out.height = cfg.height;
        }
        return true;
    };
    if (select(cfg.width, cfg.height)) return true;
    int width, height;
    return cfg.widescreen && !cfg.fullscreen && GetDesktopSize(width, height) &&
           cfg.width <= width && cfg.height <= height && select(width, height);
}

// SDL lets users drag a regular window to arbitrary sizes. Only this
// ephemeral selection may borrow the desktop without enabling Widescreen.
bool PlayerHostService::SelectWindowMode(CGameConfig window, PlayerDisplayModeEntry &native) const
{
    window.widescreen = true;
    window.fullscreen = false;
    if (m_Runtime->ResolveMode(window, m_ActiveDriver, native, true)) return true;
    // An oversized window can still enter borderless fullscreen.
    return m_Runtime->GetDesktopSize(window.width, window.height) &&
           m_Runtime->ResolveMode(window, m_ActiveDriver, native);
}

bool PlayerHostService::ResolveReturnMode(CGameConfig window, PlayerDisplayModeEntry &mode) const
{
    if (m_WindowBeforeFullscreen.width)
    {
        window.width = m_WindowBeforeFullscreen.width;
        window.height = m_WindowBeforeFullscreen.height;
        window.bpp = m_WindowBeforeFullscreen.bpp;
    }
    window.fullscreen = false;
    window.widescreen = true;
    int width = 0, height = 0;
    const bool bounded = m_Runtime->GetDesktopSize(width, height) && width > 0 && height > 0;
    if ((!bounded || (window.width <= width && window.height <= height)) &&
        m_Runtime->ResolveMode(window, m_ActiveDriver, mode))
        return true;

    // The display may have changed while fullscreen. Choose the closest
    // supported size that fits, then let the usual depth/refresh selector run.
    std::vector<PlayerDisplayModeEntry> modes;
    if (!m_Runtime->GetRawDisplayModes(m_ActiveDriver, modes)) return false;
    const PlayerDisplayModeEntry *best = nullptr;
    long long distance = 0;
    for (const auto &entry : modes)
    {
        if ((entry.bpp != 16 && entry.bpp != 32) || entry.width <= 0 || entry.height <= 0 ||
            (bounded && (entry.width > width || entry.height > height)))
            continue;
        const long long dx = entry.width - window.width;
        const long long dy = entry.height - window.height;
        const auto score = dx * dx + dy * dy;
        if (!best || score < distance)
        {
            best = &entry;
            distance = score;
        }
    }
    if (!best) return false;
    window.width = best->width;
    window.height = best->height;
    return m_Runtime->ResolveMode(window, m_ActiveDriver, mode);
}

bool PlayerHostService::ValidateDisplay(const CGameConfig &candidate, int driver, bool persist,
                                        bool live, bool mode, bool fullscreen,
                                        PlayerDisplayModeEntry &out) const
{
    // Check what a restart would load independently of the current window,
    // CLI overrides and pending previews. Widescreen is restart-only.
    if ((persist || !live || driver != m_ActiveDriver) &&
        !m_Runtime->ResolveMode(candidate, driver, out))
        return false;
    if (!live || (!mode && !fullscreen)) return true;

    CGameConfig effective = m_Runtime->GetRuntimeConfig();
    const bool applyMode = mode && driver == m_ActiveDriver;
    if (applyMode)
    {
        effective.width = candidate.width;
        effective.height = candidate.height;
        effective.bpp = candidate.bpp;
    }
    else if (!mode && m_Pending.changeMode)
    {
        effective.width = m_Pending.width;
        effective.height = m_Pending.height;
        effective.bpp = m_Pending.bpp;
    }
    if (fullscreen)
        effective.fullscreen = candidate.fullscreen;
    else if (m_Pending.changeFullscreen)
        effective.fullscreen = m_Pending.fullscreen;

    PlayerDisplayModeEntry active{};
    if (fullscreen && !effective.fullscreen && !applyMode && (mode || !m_Pending.changeMode))
    {
        // Leaving fullscreen alone must not depend on the old monitor.
        if (!ResolveReturnMode(effective, active)) active.nativeModeIndex = -1;
    }
    else if ((applyMode || fullscreen) && !m_Runtime->ResolveMode(effective, m_ActiveDriver, active))
        return false;
    if (applyMode || !mode) out = active;
    return true;
}

bool PlayerHostService::ResolveSafeDefaultDisplay(int &driver, int &width, int &height, int &bpp) const
{
    driver = 0;
    width = PLAYER_DEFAULT_WIDTH;
    height = PLAYER_DEFAULT_HEIGHT;
    bpp = PLAYER_DEFAULT_BPP;

    if (!m_Runtime || m_Runtime->GetDriverCount() <= 0)
        return true;

    CGameConfig defaults;
    defaults.width = width;
    defaults.height = height;
    defaults.bpp = bpp;
    PlayerDisplayModeEntry resolved{};
    if (m_Runtime->ResolveMode(defaults, driver, resolved))
        return true;

    std::vector<PlayerDisplayModeEntry> modes;
    if (!BuildFilteredModes(driver, BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ, modes) || modes.empty())
        return false;

    const PlayerDisplayModeEntry *bestPreferred = NULL;
    const PlayerDisplayModeEntry *bestAnySize = NULL;
    for (size_t i = 0; i < modes.size(); ++i)
    {
        const PlayerDisplayModeEntry &m = modes[i];
        if (m.width >= PLAYER_DEFAULT_WIDTH && m.height >= PLAYER_DEFAULT_HEIGHT)
        {
            if (m.bpp == PLAYER_DEFAULT_BPP)
            {
                if (!bestPreferred ||
                    (m.width * m.height < bestPreferred->width * bestPreferred->height))
                {
                    bestPreferred = &m;
                }
            }
            if (!bestAnySize ||
                (m.width * m.height < bestAnySize->width * bestAnySize->height))
            {
                bestAnySize = &m;
            }
        }
    }

    const PlayerDisplayModeEntry *chosen = bestPreferred ? bestPreferred : (bestAnySize ? bestAnySize : &modes[0]);
    width = chosen->width;
    height = chosen->height;
    bpp = chosen->bpp;
    return true;
}

bool PlayerHostService::BuildFilteredModes(int driverIndex, BP_DisplayModeFilter filter,
                                           std::vector<PlayerDisplayModeEntry> &outModes) const
{
    outModes.clear();
    if (!m_Runtime)
        return false;

    std::vector<PlayerDisplayModeEntry> raw;
    if (!m_Runtime->GetRawDisplayModes(driverIndex, raw))
        return false;

    if (filter == BP_DISPLAY_MODE_FILTER_ALL)
    {
        for (size_t i = 0; i < raw.size(); ++i)
        {
            if (raw[i].bpp > 8)
                outModes.push_back(raw[i]);
        }
        return true;
    }

    if (filter == BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ)
    {
        for (size_t i = 0; i < raw.size(); ++i)
        {
            const PlayerDisplayModeEntry &candidate = raw[i];
            if (candidate.bpp <= 8)
                continue;

            bool found = false;
            for (size_t j = 0; j < outModes.size(); ++j)
            {
                if (outModes[j].width == candidate.width &&
                    outModes[j].height == candidate.height &&
                    outModes[j].bpp == candidate.bpp)
                {
                    if (candidate.refreshRate > outModes[j].refreshRate)
                        outModes[j] = candidate;
                    found = true;
                    break;
                }
            }
            if (!found)
                outModes.push_back(candidate);
        }
        return true;
    }

    return false;
}

bp_int32_t PlayerHostService::GetInterface(const char *interfaceId, bp_uint16_t majorVersion, const void **outInterface)
{
    if (!interfaceId || !outInterface)
        return BP_ERROR_INVALID_ARGUMENT;

    *outInterface = NULL;

    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;

    if (strcmp(interfaceId, BP_HOST_INTERFACE_ID) == 0)
    {
        if (majorVersion != BP_HOST_INTERFACE_MAJOR)
            return BP_ERROR_VERSION_MISMATCH;
        *outInterface = &g_HostInterface;
        return BP_OK;
    }

    if (strcmp(interfaceId, BP_CONFIG_INTERFACE_ID) == 0)
    {
        if (majorVersion != BP_CONFIG_INTERFACE_MAJOR)
            return BP_ERROR_VERSION_MISMATCH;
        *outInterface = &g_ConfigInterface;
        return BP_OK;
    }

    if (strcmp(interfaceId, BP_DISPLAY_INTERFACE_ID) == 0)
    {
        if (majorVersion != BP_DISPLAY_INTERFACE_MAJOR)
            return BP_ERROR_VERSION_MISMATCH;
        *outInterface = &g_DisplayInterface;
        return BP_OK;
    }

    return BP_ERROR_NOT_FOUND;
}

bp_int32_t PlayerHostService::GetHostInfo(BP_HostInfo *outInfo)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outInfo || outInfo->StructSize < BP_HOST_INFO_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;

    outInfo->HostName = "BallancePlayer";
    outInfo->VersionString = PLAYER_VERSION;
    outInfo->Author = "Kakuty";
    outInfo->Description = PLAYER_DESCRIPTION;
    outInfo->MainWindowHandle = m_Runtime->GetMainWindowHandle();
    outInfo->RenderWindowHandle = m_Runtime->GetRenderWindowHandle();
    outInfo->VersionMajor = static_cast<bp_uint16_t>(PLAYER_VERSION_MAJOR);
    outInfo->VersionMinor = static_cast<bp_uint16_t>(PLAYER_VERSION_MINOR);
    outInfo->VersionPatch = static_cast<bp_uint16_t>(PLAYER_VERSION_PATCH);
    outInfo->VersionTweak = static_cast<bp_uint16_t>(PLAYER_VERSION_TWEAK);

    bp_uint32_t caps = BP_HOST_CAP_CONFIG | BP_HOST_CAP_DISPLAY;
    if (m_Runtime->IsRestartSupported())
        caps |= BP_HOST_CAP_RESTART;
#ifdef BALLANCE_STATIC_MODULES
    caps |= BP_HOST_CAP_STATIC_MODULES;
#endif
    outInfo->Capabilities = caps;
    outInfo->MainThreadId = m_MainThreadId;
    return BP_OK;
}

bp_int32_t PlayerHostService::GetPath(BP_PathKind kind, char *buffer, size_t capacity, size_t *outRequiredLength)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;

    if (kind < BP_PATH_CONFIG || kind > BP_PATH_EXECUTABLE)
        return BP_ERROR_NOT_FOUND;
    if (kind == BP_PATH_ROOT)
    {
        return CopyPathUtf8(PlayerHost::Active().installation.gameRoot, buffer, capacity, outRequiredLength);
    }
    return CopyPathUtf8(PlayerHost::Active().paths[kind], buffer, capacity, outRequiredLength);
}

bp_int32_t PlayerHostService::GetRestartState(BP_RestartState *outState)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outState || outState->StructSize < BP_RESTART_STATE_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;

    const bp_uint32_t pendingCount = CountRestartPendingSettings();
    outState->RestartSupported = m_Runtime->IsRestartSupported() ? 1 : 0;
    outState->RestartRequired = (pendingCount > 0) ? 1 : 0;
    outState->RestartScheduled = m_Runtime->IsRestartScheduled() ? 1 : 0;
    outState->PendingSettingCount = pendingCount;
    return BP_OK;
}

bp_int32_t PlayerHostService::RequestRestart(const BP_RestartRequest *request)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!request || request->StructSize < BP_RESTART_REQUEST_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;
    if ((request->Flags & ~static_cast<bp_uint32_t>(BP_RESTART_DROP_RUNTIME_CLI_ARGS)) != 0)
        return BP_ERROR_INVALID_ARGUMENT;
    if (!m_Runtime->IsRestartSupported())
        return BP_ERROR_UNSUPPORTED;
    if (m_ShuttingDown || m_Runtime->IsRestartScheduled() || m_Runtime->IsModalDialogOpen())
        return BP_ERROR_BUSY;

    if (!m_Runtime->ScheduleRestart(request->Flags))
        return BP_ERROR_INTERNAL;
    return BP_OK;
}

bp_int32_t PlayerHostService::GetRevisions(BP_ConfigRevisions *outRevisions)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outRevisions || outRevisions->StructSize < BP_CONFIG_REVISIONS_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;

    outRevisions->Reserved0 = 0;
    outRevisions->SchemaRevision = m_SchemaRevision;
    outRevisions->ValueRevision = m_ConfigValueRevision;
    return BP_OK;
}

bp_int32_t PlayerHostService::GetCategoryCount(bp_uint32_t *outCount)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outCount)
        return BP_ERROR_INVALID_ARGUMENT;
    *outCount = g_CategoryCount;
    return BP_OK;
}

bp_int32_t PlayerHostService::GetCategoryInfo(bp_uint32_t categoryIndex, BP_CategoryInfo *outInfo)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outInfo || outInfo->StructSize < BP_CATEGORY_INFO_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;
    if (categoryIndex >= g_CategoryCount)
        return BP_ERROR_NOT_FOUND;

    bp_uint32_t settingCount = 0;
    for (bp_uint32_t i = 0; i < g_SettingCount; ++i)
    {
        if (g_Settings[i].categoryIndex == categoryIndex)
            ++settingCount;
    }

    outInfo->CategoryIndex = categoryIndex;
    outInfo->Id = g_Categories[categoryIndex].id;
    outInfo->Label = g_Categories[categoryIndex].label;
    outInfo->Description = g_Categories[categoryIndex].description;
    outInfo->SettingCount = settingCount;
    return BP_OK;
}

bp_int32_t PlayerHostService::GetSettingCount(bp_uint32_t *outCount)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outCount)
        return BP_ERROR_INVALID_ARGUMENT;
    *outCount = g_SettingCount;
    return BP_OK;
}

bp_int32_t PlayerHostService::GetSettingSchema(bp_uint32_t settingIndex, BP_SettingSchema *outSchema)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outSchema || outSchema->StructSize < BP_SETTING_SCHEMA_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;
    if (settingIndex >= g_SettingCount)
        return BP_ERROR_NOT_FOUND;

    const SettingDef &def = g_Settings[settingIndex];
    outSchema->SettingIndex = settingIndex;
    outSchema->Section = def.section;
    outSchema->Key = def.key;
    outSchema->Label = def.label;
    outSchema->Description = def.description;
    outSchema->CategoryIndex = def.categoryIndex;
    outSchema->Type = def.type;
    outSchema->Semantic = def.semantic;
    outSchema->Flags = def.flags;
    outSchema->DefaultValue = (def.type == BP_VALUE_BOOL)
        ? MakeBoolValue(def.defaultValue != 0)
        : MakeIntValue(def.defaultValue);
    outSchema->MinIntValue = def.minIntValue;
    outSchema->MaxIntValue = def.maxIntValue;
    outSchema->ChoiceCount = def.choiceCount;
    outSchema->Reserved0 = 0;

    if (def.fieldIndex == CGameConfig::eField_driver)
    {
        const int driverCount = m_Runtime->GetDriverCount();
        if (driverCount > 0)
        {
            outSchema->Flags |= BP_SETTING_HAS_RANGE;
            outSchema->MinIntValue = 0;
            outSchema->MaxIntValue = driverCount - 1;
        }
    }
    return BP_OK;
}

bp_int32_t PlayerHostService::FindSetting(const char *section, const char *key, bp_uint32_t *outSettingIndex)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!section || !key || !outSettingIndex)
        return BP_ERROR_INVALID_ARGUMENT;

    for (bp_uint32_t i = 0; i < g_SettingCount; ++i)
    {
        if (strcmp(g_Settings[i].section, section) == 0 &&
            strcmp(g_Settings[i].key, key) == 0)
        {
            *outSettingIndex = i;
            return BP_OK;
        }
    }
    return BP_ERROR_NOT_FOUND;
}

bp_int32_t PlayerHostService::GetChoiceInfo(bp_uint32_t settingIndex, bp_uint32_t choiceIndex, BP_SettingChoice *outChoice)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outChoice || outChoice->StructSize < BP_SETTING_CHOICE_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;
    if (settingIndex >= g_SettingCount)
        return BP_ERROR_NOT_FOUND;

    const SettingDef &def = g_Settings[settingIndex];
    if (!def.choices || choiceIndex >= def.choiceCount)
        return BP_ERROR_NOT_FOUND;

    outChoice->Value = def.choices[choiceIndex].value;
    outChoice->Key = def.choices[choiceIndex].key;
    outChoice->Label = def.choices[choiceIndex].label;
    return BP_OK;
}

bp_int32_t PlayerHostService::GetSettingState(bp_uint32_t settingIndex, BP_SettingState *outState)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outState || outState->StructSize < BP_SETTING_STATE_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;
    if (settingIndex >= g_SettingCount)
        return BP_ERROR_NOT_FOUND;

    const SettingDef &def = g_Settings[settingIndex];
    const auto live = ActiveMode();
    switch (def.fieldIndex)
    {
    case CGameConfig::eField_width: outState->RuntimeValue = MakeIntValue(live.width); break;
    case CGameConfig::eField_height: outState->RuntimeValue = MakeIntValue(live.height); break;
    case CGameConfig::eField_bpp: outState->RuntimeValue = MakeIntValue(live.bpp); break;
    default: outState->RuntimeValue = ReadFieldFromConfig(m_Runtime->GetRuntimeConfig(), def.fieldIndex); break;
    }
    outState->PersistentValue = def.fieldIndex == CGameConfig::eField_driver
        ? MakeIntValue(PersistentDriver())
        : ReadFieldFromConfig(m_Runtime->GetPersistentConfig(), def.fieldIndex);
    outState->StartupValue = m_HasStartupConfig
        ? ReadFieldFromConfig(m_StartupConfig, def.fieldIndex)
        : outState->RuntimeValue;

    bp_uint32_t flags = BP_SETTING_STATE_NONE;
    if (m_CliOverridden[def.fieldIndex])
        flags |= BP_SETTING_STATE_CLI_OVERRIDDEN;
    if (IsSettingRestartPending(settingIndex))
        flags |= BP_SETTING_STATE_RESTART_PENDING;
    if (IsSettingDeferredPending(settingIndex))
        flags |= BP_SETTING_STATE_DEFERRED_PENDING;
    outState->StateFlags = flags;
    return BP_OK;
}

bp_int32_t PlayerHostService::ApplyEdits(const BP_ConfigApplyRequest *request, BP_ConfigApplyResult *outResult)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!request || request->StructSize < BP_CONFIG_APPLY_REQUEST_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;
    if (outResult && outResult->StructSize < BP_CONFIG_APPLY_RESULT_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;
    if ((request->Flags & ~static_cast<bp_uint32_t>(
            BP_APPLY_NO_PERSIST | BP_APPLY_NO_LIVE | BP_APPLY_VALIDATE_ONLY)) != 0)
        return BP_ERROR_INVALID_ARGUMENT;
    if (request->EditCount > 0 && !request->Edits)
        return BP_ERROR_INVALID_ARGUMENT;

    if (outResult)
    {
        outResult->AppliedLiveCount = 0;
        outResult->NewValueRevision = m_ConfigValueRevision;
        outResult->FailedEditIndex = static_cast<size_t>(-1);
        outResult->DeferredCount = 0;
        outResult->RestartPendingCount = CountRestartPendingSettings();
        outResult->SavedToDisk = 0;
        outResult->RestartRequired = (outResult->RestartPendingCount > 0) ? 1 : 0;
        outResult->Reserved0 = 0;
    }

    if (request->ExpectedSchemaRevision != 0 && request->ExpectedSchemaRevision != m_SchemaRevision)
        return BP_ERROR_CONFLICT;
    if (request->ExpectedValueRevision != 0 && request->ExpectedValueRevision != m_ConfigValueRevision)
        return BP_ERROR_CONFLICT;

    if (request->EditCount == 0)
        return BP_OK;

    std::vector<bp_uint32_t> resolvedIndices;
    resolvedIndices.reserve(request->EditCount);
    std::vector<bool> seen(g_SettingCount, false);

    const bool shouldPersist = (request->Flags & BP_APPLY_NO_PERSIST) == 0;
    CGameConfig candidatePersistent = shouldPersist ? m_Runtime->GetPersistentConfig()
                                                    : m_Runtime->GetRuntimeConfig();
    int candidateDriver = shouldPersist ? PersistentDriver() : candidatePersistent.driver;
    bool touchedDisplayCoupled = false;
    bool touchedWidescreen = false;
    bool touchedFullscreen = false;
    bool touchedWindowStyle = false;
    bool touchedWindowPos = false;
    bool touchedClipCursor = false;
    bool touchedVerbose = false;
    bool touchedAlwaysHandleInput = false;

    for (size_t i = 0; i < request->EditCount; ++i)
    {
        const BP_ConfigEdit &edit = request->Edits[i];
        if (edit.StructSize < BP_CONFIG_EDIT_1_0_SIZE || !edit.Section || !edit.Key)
        {
            if (outResult) outResult->FailedEditIndex = i;
            return BP_ERROR_INVALID_ARGUMENT;
        }

        bp_uint32_t idx = 0;
        if (FindSetting(edit.Section, edit.Key, &idx) != BP_OK)
        {
            if (outResult) outResult->FailedEditIndex = i;
            return BP_ERROR_NOT_FOUND;
        }

        if (seen[idx])
        {
            if (outResult) outResult->FailedEditIndex = i;
            return BP_ERROR_INVALID_ARGUMENT;
        }
        seen[idx] = true;

        const SettingDef &def = g_Settings[idx];
        if ((def.flags & BP_SETTING_READ_ONLY) != 0)
        {
            if (outResult) outResult->FailedEditIndex = i;
            return BP_ERROR_UNSUPPORTED;
        }
        if (edit.NewValue.Type != def.type)
        {
            if (outResult) outResult->FailedEditIndex = i;
            return BP_ERROR_TYPE_MISMATCH;
        }

        if (edit.HasBaseValue != 0)
        {
            if (edit.BaseValue.Type != def.type)
            {
                if (outResult) outResult->FailedEditIndex = i;
                return BP_ERROR_TYPE_MISMATCH;
            }
            BP_SettingValue currentVal = def.fieldIndex == CGameConfig::eField_driver
                ? MakeIntValue(PersistentDriver())
                : ReadFieldFromConfig(m_Runtime->GetPersistentConfig(), def.fieldIndex);
            if (!ValuesEqual(currentVal, edit.BaseValue))
            {
                if (outResult) outResult->FailedEditIndex = i;
                return BP_ERROR_CONFLICT;
            }
        }

        if (def.type == BP_VALUE_INT)
        {
            if (def.choiceCount > 0 && !IsValidChoice(def, edit.NewValue.Data.IntValue))
            {
                if (outResult) outResult->FailedEditIndex = i;
                return BP_ERROR_OUT_OF_RANGE;
            }
            if ((def.flags & BP_SETTING_HAS_RANGE) != 0)
            {
                if (edit.NewValue.Data.IntValue < def.minIntValue ||
                    edit.NewValue.Data.IntValue > def.maxIntValue)
                {
                    if (outResult) outResult->FailedEditIndex = i;
                    return BP_ERROR_OUT_OF_RANGE;
                }
            }
            if (def.fieldIndex == CGameConfig::eField_driver)
            {
                const int driverCount = m_Runtime->GetDriverCount();
                if (edit.NewValue.Data.IntValue < 0 ||
                    (driverCount > 0 && edit.NewValue.Data.IntValue >= driverCount))
                {
                    if (outResult) outResult->FailedEditIndex = i;
                    return BP_ERROR_OUT_OF_RANGE;
                }
            }
        }

        WriteFieldToConfig(candidatePersistent, def.fieldIndex, edit.NewValue);
        if (def.fieldIndex == CGameConfig::eField_driver)
        {
            candidateDriver = edit.NewValue.Data.IntValue;
            if (!m_Drivers.Encode(candidateDriver, candidatePersistent))
                return BP_ERROR_OUT_OF_RANGE;
        }
        resolvedIndices.push_back(idx);

        if (def.fieldIndex == CGameConfig::eField_widescreen)
            touchedWidescreen = true;
        else if (IsDisplayCoupledField(def.fieldIndex))
            touchedDisplayCoupled = true;
        else if (def.fieldIndex == CGameConfig::eField_fullscreen)
            touchedFullscreen = true;
        else if (def.fieldIndex == CGameConfig::eField_borderless)
            touchedWindowStyle = true;
        else if (def.fieldIndex == CGameConfig::eField_posX || def.fieldIndex == CGameConfig::eField_posY)
            touchedWindowPos = true;
        else if (def.fieldIndex == CGameConfig::eField_clipCursor)
            touchedClipCursor = true;
        else if (def.fieldIndex == CGameConfig::eField_verbose)
            touchedVerbose = true;
        else if (def.fieldIndex == CGameConfig::eField_alwaysHandleInput)
            touchedAlwaysHandleInput = true;
    }

    const bool shouldLive = (request->Flags & BP_APPLY_NO_LIVE) == 0 && !m_ShuttingDown;
    PlayerDisplayModeEntry resolved{};
    if ((touchedDisplayCoupled || touchedFullscreen || touchedWidescreen) &&
        !ValidateDisplay(candidatePersistent, candidateDriver, shouldPersist, shouldLive,
                         touchedDisplayCoupled, touchedFullscreen, resolved))
        return BP_ERROR_OUT_OF_RANGE;

    if ((request->Flags & BP_APPLY_VALIDATE_ONLY) != 0)
        return BP_OK;

    if (!shouldLive && !shouldPersist)
        return BP_OK;
    if (shouldPersist)
    {
        if (!candidatePersistent.SaveToIni())
            return BP_ERROR_IO_FAILED;
        m_Runtime->GetPersistentConfig() = candidatePersistent;
    }

    if (touchedWindowPos)
    {
        ++m_PositionRevision;
        m_Pending.hasWindowPos = false;
    }
    if (touchedWindowStyle) m_Pending.hasWindowStyle = false;
    if (touchedClipCursor) m_Pending.hasClipCursor = false;
    const bool displayDeferred = QueueDisplay(candidatePersistent, candidateDriver, shouldLive,
                                              touchedDisplayCoupled, touchedFullscreen);

    bp_uint32_t liveCount = 0;
    bp_uint32_t deferredCount = 0;

    if (shouldLive)
    {
        CGameConfig &runtimeCfg = m_Runtime->GetRuntimeConfig();

        if (touchedVerbose)
        {
            runtimeCfg.verbose = candidatePersistent.verbose;
            m_CliOverridden[CGameConfig::eField_verbose] = false;
            m_Runtime->ApplyVerbose(runtimeCfg.verbose);
            ++liveCount;
        }

        if (touchedAlwaysHandleInput)
        {
            runtimeCfg.alwaysHandleInput = candidatePersistent.alwaysHandleInput;
            m_CliOverridden[CGameConfig::eField_alwaysHandleInput] = false;
            ++liveCount;
        }

        if (touchedClipCursor)
        {
            m_CliOverridden[CGameConfig::eField_clipCursor] = false;
            m_Pending.hasClipCursor = true;
            m_Pending.clipCursor = candidatePersistent.clipCursor;
            ++deferredCount;
        }

        if (touchedWindowStyle)
        {
            m_Pending.borderless = candidatePersistent.borderless;
            m_CliOverridden[CGameConfig::eField_borderless] = false;
            m_Pending.hasWindowStyle = true;
            ++deferredCount;
        }

        if (touchedWindowPos)
        {
            const bool center = (candidatePersistent.posX == BP_WINDOW_COORD_AUTO ||
                                 candidatePersistent.posY == BP_WINDOW_COORD_AUTO);
            m_Pending.persistPosition = shouldPersist;
            m_CliOverridden[CGameConfig::eField_posX] = false;
            m_CliOverridden[CGameConfig::eField_posY] = false;
            m_Pending.hasWindowPos = true;
            m_Pending.posX = candidatePersistent.posX;
            m_Pending.posY = candidatePersistent.posY;
            m_Pending.centerWindow = center;
            ++deferredCount;
        }

        if (displayDeferred) ++deferredCount;
    }

    ++m_ConfigValueRevision;
    if (touchedDisplayCoupled || touchedFullscreen || touchedWidescreen)
        ++m_DisplayRevision;

    if (outResult)
    {
        const bp_uint32_t restartPending = CountRestartPendingSettings();
        outResult->AppliedLiveCount = liveCount;
        outResult->NewValueRevision = m_ConfigValueRevision;
        outResult->FailedEditIndex = static_cast<size_t>(-1);
        outResult->DeferredCount = deferredCount;
        outResult->RestartPendingCount = restartPending;
        outResult->SavedToDisk = shouldPersist ? 1 : 0;
        outResult->RestartRequired = (restartPending > 0) ? 1 : 0;
        outResult->Reserved0 = 0;
    }

    return BP_OK;
}

bp_int32_t PlayerHostService::Save()
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    return m_Runtime->GetPersistentConfig().SaveToIni() ? BP_OK : BP_ERROR_IO_FAILED;
}

bp_int32_t PlayerHostService::ResetDefaults(const char *section, bp_uint32_t applyFlags, BP_ConfigApplyResult *outResult)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if ((applyFlags & ~static_cast<bp_uint32_t>(
            BP_APPLY_NO_PERSIST | BP_APPLY_NO_LIVE | BP_APPLY_VALIDATE_ONLY)) != 0)
        return BP_ERROR_INVALID_ARGUMENT;

    if (section != NULL)
    {
        bool foundSection = false;
        for (bp_uint32_t c = 0; c < g_CategoryCount; ++c)
        {
            if (strcmp(g_Categories[c].id, section) == 0)
            {
                foundSection = true;
                break;
            }
        }
        if (!foundSection)
            return BP_ERROR_NOT_FOUND;
    }

    int safeDriver = 0;
    int safeWidth = PLAYER_DEFAULT_WIDTH;
    int safeHeight = PLAYER_DEFAULT_HEIGHT;
    int safeBpp = PLAYER_DEFAULT_BPP;
    const bool resettingGraphics = (section == NULL || strcmp(section, "Graphics") == 0);
    if (resettingGraphics)
        ResolveSafeDefaultDisplay(safeDriver, safeWidth, safeHeight, safeBpp);

    std::vector<BP_ConfigEdit> edits;
    for (bp_uint32_t i = 0; i < g_SettingCount; ++i)
    {
        const SettingDef &def = g_Settings[i];
        if (section != NULL && strcmp(def.section, section) != 0)
            continue;

        BP_ConfigEdit edit;
        memset(&edit, 0, sizeof(edit));
        edit.StructSize = sizeof(edit);
        edit.HasBaseValue = 0;
        edit.Section = def.section;
        edit.Key = def.key;

        if (def.fieldIndex == CGameConfig::eField_driver)
            edit.NewValue = MakeIntValue(safeDriver);
        else if (def.fieldIndex == CGameConfig::eField_width)
            edit.NewValue = MakeIntValue(safeWidth);
        else if (def.fieldIndex == CGameConfig::eField_height)
            edit.NewValue = MakeIntValue(safeHeight);
        else if (def.fieldIndex == CGameConfig::eField_bpp)
            edit.NewValue = MakeIntValue(safeBpp);
        else
            edit.NewValue = (def.type == BP_VALUE_BOOL)
                ? MakeBoolValue(def.defaultValue != 0)
                : MakeIntValue(def.defaultValue);

        edits.push_back(edit);
    }

    BP_ConfigApplyRequest req;
    memset(&req, 0, sizeof(req));
    req.StructSize = sizeof(req);
    req.Flags = applyFlags;
    req.ExpectedSchemaRevision = m_SchemaRevision;
    req.ExpectedValueRevision = 0;
    req.Edits = edits.empty() ? NULL : &edits[0];
    req.EditCount = edits.size();

    return ApplyEdits(&req, outResult);
}

bp_int32_t PlayerHostService::GetDisplayRevision(bp_uint64_t *outRevision)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outRevision)
        return BP_ERROR_INVALID_ARGUMENT;
    *outRevision = m_DisplayRevision;
    return BP_OK;
}

bp_int32_t PlayerHostService::GetDisplayState(BP_DisplayState *outState)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outState || outState->StructSize < BP_DISPLAY_STATE_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;

    const auto live = ActiveMode();
    const CGameConfig &persistentCfg = m_Runtime->GetPersistentConfig();

    int refreshRate = live.refreshRate;
    std::vector<PlayerDisplayModeEntry> rawModes;
    if (!m_FullscreenMode.width && m_Runtime->GetRawDisplayModes(m_ActiveDriver, rawModes))
    {
        for (size_t i = 0; i < rawModes.size(); ++i)
        {
            if (rawModes[i].nativeModeIndex == live.nativeModeIndex)
            {
                refreshRate = rawModes[i].refreshRate;
                break;
            }
        }
    }

    outState->Reserved0 = 0;
    outState->Revision = m_DisplayRevision;
    outState->Driver = m_ActiveDriver;
    outState->PersistentDriver = PersistentDriver();
    outState->NativeScreenMode = live.nativeModeIndex;
    outState->Width = live.width;
    outState->Height = live.height;
    outState->Bpp = live.bpp;
    outState->RefreshRate = refreshRate;
    outState->FullScreen = persistentCfg.fullscreen ? 1 : 0;
    outState->RenderFullScreen = m_Runtime->IsRenderFullscreen() ? 1 : 0;
    outState->TransitionPending = m_Pending.hasDisplay ? 1 : 0;
    outState->LastApplyStatus = m_LastDisplayApplyStatus;
    CopyFixedUtf8(outState->LastApplyMessage, sizeof(outState->LastApplyMessage),
                  &outState->LastApplyMessageLength, m_LastDisplayApplyMessage);
    return BP_OK;
}

bp_int32_t PlayerHostService::GetDriverCount(bp_uint32_t *outCount)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outCount)
        return BP_ERROR_INVALID_ARGUMENT;

    int count = m_Runtime->GetDriverCount();
    *outCount = (count > 0) ? static_cast<bp_uint32_t>(count) : 0;
    return BP_OK;
}

bp_int32_t PlayerHostService::GetDriverInfo(bp_int32_t driverIndex, BP_DriverInfo *outInfo)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outInfo || outInfo->StructSize < BP_DRIVER_INFO_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;
    if (driverIndex < 0 || driverIndex >= m_Runtime->GetDriverCount())
        return BP_ERROR_NOT_FOUND;

    std::string name;
    std::string desc;
    int rawModeCount = 0;
    unsigned int flags = 0;
    if (!m_Runtime->GetDriverInfo(driverIndex, name, desc, rawModeCount, flags))
        return BP_ERROR_NOT_FOUND;

    outInfo->DriverIndex = driverIndex;
    outInfo->RawModeCount = (rawModeCount > 0) ? static_cast<bp_uint32_t>(rawModeCount) : 0;
    outInfo->Flags = flags;
    CopyFixedUtf8(outInfo->Name, sizeof(outInfo->Name), &outInfo->NameLength, name);
    CopyFixedUtf8(outInfo->Description, sizeof(outInfo->Description), &outInfo->DescriptionLength, desc);
    return BP_OK;
}

bp_int32_t PlayerHostService::GetDisplayModeCount(bp_int32_t driverIndex, BP_DisplayModeFilter filter, bp_uint32_t *outCount)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outCount)
        return BP_ERROR_INVALID_ARGUMENT;
    if (filter != BP_DISPLAY_MODE_FILTER_ALL && filter != BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ)
        return BP_ERROR_INVALID_ARGUMENT;
    if (driverIndex < 0 || driverIndex >= m_Runtime->GetDriverCount())
        return BP_ERROR_NOT_FOUND;

    std::vector<PlayerDisplayModeEntry> modes;
    if (!BuildFilteredModes(driverIndex, filter, modes))
        return BP_ERROR_NOT_FOUND;

    *outCount = static_cast<bp_uint32_t>(modes.size());
    return BP_OK;
}

bp_int32_t PlayerHostService::GetDisplayModeInfo(bp_int32_t driverIndex, bp_uint32_t modeIndex,
                                                 BP_DisplayModeFilter filter, BP_DisplayModeInfo *outInfo)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outInfo || outInfo->StructSize < BP_DISPLAY_MODE_INFO_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;
    if (filter != BP_DISPLAY_MODE_FILTER_ALL && filter != BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ)
        return BP_ERROR_INVALID_ARGUMENT;
    if (driverIndex < 0 || driverIndex >= m_Runtime->GetDriverCount())
        return BP_ERROR_NOT_FOUND;

    std::vector<PlayerDisplayModeEntry> modes;
    if (!BuildFilteredModes(driverIndex, filter, modes) || modeIndex >= modes.size())
        return BP_ERROR_NOT_FOUND;

    const PlayerDisplayModeEntry &m = modes[modeIndex];
    const auto live = ActiveMode();

    bp_uint32_t flags = BP_DISPLAY_MODE_NONE;
    if (m.width * 3 != m.height * 4)
        flags |= BP_DISPLAY_MODE_WIDESCREEN;
    if (m.width > 1600)
        flags |= BP_DISPLAY_MODE_HIGH_RES;
    if (driverIndex == m_ActiveDriver && m.width == live.width &&
        m.height == live.height && m.bpp == live.bpp &&
        (filter == BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ || m.nativeModeIndex == live.nativeModeIndex))
    {
        flags |= BP_DISPLAY_MODE_CURRENT;
    }

    outInfo->NativeModeIndex = m.nativeModeIndex;
    outInfo->Width = m.width;
    outInfo->Height = m.height;
    outInfo->Bpp = m.bpp;
    outInfo->RefreshRate = m.refreshRate;
    outInfo->Flags = flags;
    return BP_OK;
}

bp_int32_t PlayerHostService::ApplyDisplay(const BP_DisplayApplyRequest *request, BP_DisplayApplyResult *outResult)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!request || request->StructSize < BP_DISPLAY_APPLY_REQUEST_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;
    if (outResult && outResult->StructSize < BP_DISPLAY_APPLY_RESULT_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;
    if ((request->ApplyFlags & ~static_cast<bp_uint32_t>(
            BP_APPLY_NO_PERSIST | BP_APPLY_NO_LIVE | BP_APPLY_VALIDATE_ONLY)) != 0)
        return BP_ERROR_INVALID_ARGUMENT;
    if ((request->FieldMask & ~static_cast<bp_uint32_t>(
            BP_DISPLAY_FIELD_DRIVER | BP_DISPLAY_FIELD_MODE | BP_DISPLAY_FIELD_FULLSCREEN)) != 0)
        return BP_ERROR_INVALID_ARGUMENT;
    if (m_Runtime->IsModalDialogOpen())
        return BP_ERROR_BUSY;

    if (request->ExpectedRevision != 0 && request->ExpectedRevision != m_DisplayRevision)
        return BP_ERROR_CONFLICT;

    const bool shouldPersist = (request->ApplyFlags & BP_APPLY_NO_PERSIST) == 0;
    const CGameConfig &persistentCfg = shouldPersist ? m_Runtime->GetPersistentConfig()
                                                    : m_Runtime->GetRuntimeConfig();
    int targetDriver = shouldPersist ? PersistentDriver() : persistentCfg.driver;
    int targetWidth = persistentCfg.width;
    int targetHeight = persistentCfg.height;
    int targetBpp = persistentCfg.bpp;
    bool targetFullscreen = persistentCfg.fullscreen;

    const bool hasDriver = (request->FieldMask & BP_DISPLAY_FIELD_DRIVER) != 0;
    const bool hasMode = (request->FieldMask & BP_DISPLAY_FIELD_MODE) != 0;
    const bool hasFullscreen = (request->FieldMask & BP_DISPLAY_FIELD_FULLSCREEN) != 0;

    if (hasDriver)
        targetDriver = static_cast<int>(request->Driver);
    if (hasMode)
    {
        targetWidth = static_cast<int>(request->Width);
        targetHeight = static_cast<int>(request->Height);
        targetBpp = static_cast<int>(request->Bpp);
    }
    if (hasFullscreen)
        targetFullscreen = (request->FullScreen != 0);

    const int driverCount = m_Runtime->GetDriverCount();
    if (targetDriver < 0 || (driverCount > 0 && targetDriver >= driverCount))
        return BP_ERROR_OUT_OF_RANGE;

    CGameConfig persistent = persistentCfg;
    if (hasDriver && !m_Drivers.Encode(targetDriver, persistent))
        return BP_ERROR_OUT_OF_RANGE;
    persistent.width = targetWidth;
    persistent.height = targetHeight;
    persistent.bpp = targetBpp;
    persistent.fullscreen = targetFullscreen;
    const bool shouldLive = (request->ApplyFlags & BP_APPLY_NO_LIVE) == 0 && !m_ShuttingDown;
    PlayerDisplayModeEntry resolved{};
    resolved.nativeModeIndex = m_Runtime->GetRuntimeConfig().screenMode;
    if (request->FieldMask != BP_DISPLAY_FIELD_NONE &&
        !ValidateDisplay(persistent, targetDriver, shouldPersist, shouldLive,
                         hasDriver || hasMode, hasFullscreen, resolved))
        return BP_ERROR_OUT_OF_RANGE;

    if (outResult)
    {
        outResult->ResolvedNativeModeIndex = resolved.nativeModeIndex;
        outResult->NewDisplayRevision = m_DisplayRevision;
        outResult->NewConfigRevision = m_ConfigValueRevision;
        outResult->Deferred = 0;
        outResult->SavedToDisk = 0;
        outResult->RestartRequired = 0;
        outResult->Reserved0 = 0;
    }

    if (request->FieldMask == BP_DISPLAY_FIELD_NONE ||
        (request->ApplyFlags & BP_APPLY_VALIDATE_ONLY) != 0)
    {
        return BP_OK;
    }

    if (shouldPersist)
    {
        if (!persistent.SaveToIni())
            return BP_ERROR_IO_FAILED;
        m_Runtime->GetPersistentConfig() = persistent;
    }
    else if (!shouldLive)
        return BP_OK;

    const bool deferred = QueueDisplay(persistent, targetDriver, shouldLive, hasDriver || hasMode, hasFullscreen);

    ++m_DisplayRevision;
    ++m_ConfigValueRevision;

    const bool driverNeedsRestart = targetDriver != m_ActiveDriver;
    const bool bppNeedsRestart = m_HasStartupConfig && (resolved.bpp != m_StartupConfig.bpp);

    if (outResult)
    {
        outResult->ResolvedNativeModeIndex = resolved.nativeModeIndex;
        outResult->NewDisplayRevision = m_DisplayRevision;
        outResult->NewConfigRevision = m_ConfigValueRevision;
        outResult->Deferred = deferred ? 1 : 0;
        outResult->SavedToDisk = shouldPersist ? 1 : 0;
        outResult->RestartRequired = (driverNeedsRestart || bppNeedsRestart) ? 1 : 0;
        outResult->Reserved0 = 0;
    }

    return BP_OK;
}

// A successful user action changes the live window even when the driver
// selected for the next launch does not support the same combination.
void PlayerHostService::SaveDisplayPreference(const CGameConfig &candidate)
{
    PlayerDisplayModeEntry mode{};
    if (m_Runtime->ResolveMode(candidate, PersistentDriver(), mode))
        m_Runtime->GetPersistentConfig() = candidate;
}

void PlayerHostService::CommitWindowMode(bp_uint64_t revision)
{
    m_WindowBeforeFullscreen = {};
    // SDL and CK can dispatch callbacks while applying a window change.
    // A newer request owns both its saved value and its pending action.
    if (revision == m_ModeRevision)
    {
        SupersedeDisplay(true, false);
        const auto &live = m_Runtime->GetRuntimeConfig();
        CGameConfig candidate = m_Runtime->GetPersistentConfig();
        candidate.width = live.width;
        candidate.height = live.height;
        candidate.bpp = live.bpp;
        SaveDisplayPreference(candidate);
    }
    NotifyDisplayChanged(true);
}

// Alt+Enter and TT player commands toggle the live window. A custom
// window can use borderless desktop fullscreen for this session only.
bool PlayerHostService::SetUserFullscreen(bool fullscreen)
{
    if (!m_Runtime || m_ShuttingDown) return false;

    auto &live = m_Runtime->GetRuntimeConfig();
    CGameConfig target = live;
    const bool wasTemporary = m_WindowBeforeFullscreen.width != 0;
    PlayerDisplayModeEntry window{};
    if (fullscreen && !live.fullscreen)
    {
        // Resolve the window first. For custom sizes its native selection
        // is the desktop, but its logical size must survive the round trip.
        PlayerDisplayModeEntry selection{};
        if (SelectWindowMode(live, selection) &&
            (selection.width != live.width || selection.height != live.height))
        {
            window = {live.screenMode, live.width, live.height, live.bpp, 0};
            target.width = selection.width;
            target.height = selection.height;
            target.bpp = selection.bpp;
        }
    }
    target.fullscreen = fullscreen;
    const auto revision = m_FullscreenRevision;
    if (!DispatchDisplay(target, false, true))
    {
        NotifyDisplayChanged(false);
        return false;
    }

    if (window.width)
    {
        // SDL is already borderless. Avoid resizing the decorated window
        // to desktop size before entering fullscreen.
        m_WindowBeforeFullscreen = window;
        live.width = target.width;
        live.height = target.height;
    }
    if (revision == m_FullscreenRevision)
    {
        SupersedeDisplay(false, true);
        if (!window.width && !wasTemporary)
        {
            CGameConfig restart = m_Runtime->GetPersistentConfig();
            restart.fullscreen = fullscreen;
            SaveDisplayPreference(restart);
        }
    }
    NotifyDisplayChanged(true);
    return true;
}

// A deferred action may outlive a resize, a superseding edit or a change
// in the available modes. Resolve the effective request at the point of use.
bool PlayerHostService::DispatchDisplay(CGameConfig target, bool changeMode, bool changeFullscreen)
{
    PlayerDisplayModeEntry resolved{};
    const bool leaving = !changeMode && changeFullscreen && !target.fullscreen;
    if (leaving)
    {
        // If the driver has lost all modes, still allow SDL to leave
        // fullscreen. OnSize will report the resulting window dimensions.
        if (ResolveReturnMode(target, resolved))
            changeMode = m_WindowBeforeFullscreen.width || resolved.width != target.width ||
                         resolved.height != target.height || resolved.bpp != target.bpp ||
                         resolved.nativeModeIndex != target.screenMode;
        else
            resolved.nativeModeIndex = -1;
    }
    else if (target.driver != m_ActiveDriver || !m_Runtime->ResolveMode(target, m_ActiveDriver, resolved))
    {
        m_LastDisplayApplyStatus = BP_ERROR_OUT_OF_RANGE;
        m_LastDisplayApplyMessage = "Display transition cancelled: unsupported mode " +
            std::to_string(target.width) + "x" + std::to_string(target.height) +
            (target.fullscreen ? " fullscreen" : " windowed");
        return false;
    }

    // GoFullscreen reads the live depth when creating the CK device. A
    // fullscreen-only request can change that depth or the native index
    // without ever resizing the decorated window.
    auto &live = m_Runtime->GetRuntimeConfig();
    const bool enterOnly = changeFullscreen && target.fullscreen && !changeMode;
    const int previousDepth = live.bpp;
    if (enterOnly) live.bpp = resolved.bpp;
    std::string error;
    if (!m_Runtime->ApplyDisplayTransition(m_ActiveDriver, changeMode ? &resolved : nullptr,
                                          changeFullscreen, target.fullscreen, error))
    {
        if (enterOnly) live.bpp = previousDepth;
        m_LastDisplayApplyStatus = BP_ERROR_INTERNAL;
        m_LastDisplayApplyMessage = error.empty() ? "Failed to apply display configuration." : error;
        return false;
    }
    if (enterOnly || (leaving && resolved.nativeModeIndex < 0))
        live.screenMode = resolved.nativeModeIndex;
    if (changeMode || leaving) m_WindowBeforeFullscreen = {};
    RefreshFullscreenMode();
    m_LastDisplayApplyStatus = BP_OK;
    m_LastDisplayApplyMessage.clear();
    return true;
}

void PlayerHostService::DrainPendingActions()
{
    if (!m_Runtime || m_ShuttingDown || m_Runtime->IsModalDialogOpen())
        return;

    bool anyApplied = false;
    bool displayStateChanged = false;

    if (m_Pending.hasDisplay)
    {
        const bool targetFs = m_Pending.changeFullscreen
            ? m_Pending.fullscreen
            : m_Runtime->GetRuntimeConfig().fullscreen;

        // Defer entering fullscreen while window is unfocused (Alt+Tab).
        if (targetFs && !m_Runtime->IsWindowFocused())
        {
            // Keep m_Pending.hasDisplay queued until focus returns.
        }
        else
        {
            CGameConfig target = m_Runtime->GetRuntimeConfig();
            const bool changeMode = m_Pending.changeMode;
            const bool changeFullscreen = m_Pending.changeFullscreen;
            if (changeMode)
            {
                target.driver = m_Pending.driver;
                target.width = m_Pending.width;
                target.height = m_Pending.height;
                target.bpp = m_Pending.bpp;
            }
            target.fullscreen = targetFs;
            // Consume before calling the adapter, which may deliver window messages.
            SupersedeDisplay(changeMode, changeFullscreen);
            DispatchDisplay(target, changeMode, changeFullscreen);
            displayStateChanged = true;
            anyApplied = true;
        }
    }

    if (m_Pending.hasWindowStyle)
    {
        m_Pending.hasWindowStyle = false;
        m_Runtime->GetRuntimeConfig().borderless = m_Pending.borderless;
        if (!m_Runtime->IsRenderFullscreen())
            m_Runtime->ApplyWindowedStyle();
        anyApplied = true;
    }

    if (m_Pending.hasWindowPos)
    {
        const int reqX = m_Pending.posX;
        const int reqY = m_Pending.posY;
        const bool center = m_Pending.centerWindow;
        const bool persist = m_Pending.persistPosition;
        const auto revision = m_PositionRevision;
        m_Pending.hasWindowPos = false;
        m_Pending.centerWindow = false;

        if (!m_Runtime->IsRenderFullscreen())
        {
            int actualX = reqX;
            int actualY = reqY;
            if (m_Runtime->ApplyWindowPosition(reqX, reqY, center, actualX, actualY))
            {
                CGameConfig &runtimeCfg = m_Runtime->GetRuntimeConfig();
                CGameConfig &persistentCfg = m_Runtime->GetPersistentConfig();
                runtimeCfg.posX = actualX;
                runtimeCfg.posY = actualY;
                // A window operation can deliver messages synchronously. Never
                // write its result over a newer request, or persist a live preview.
                if (persist && revision == m_PositionRevision &&
                    persistentCfg.posX == reqX && persistentCfg.posY == reqY &&
                    (actualX != reqX || actualY != reqY))
                {
                    CGameConfig adjusted = persistentCfg;
                    adjusted.posX = actualX;
                    adjusted.posY = actualY;
                    if (adjusted.SaveToIni())
                        persistentCfg = adjusted;
                }
            }
        }
        anyApplied = true;
    }

    if (m_Pending.hasClipCursor)
    {
        const bool clip = m_Pending.clipCursor;
        m_Pending.hasClipCursor = false;
        m_Runtime->GetRuntimeConfig().clipCursor = clip;
        m_Runtime->ApplyClipCursor(clip);
        anyApplied = true;
    }

    if (displayStateChanged)
        ++m_DisplayRevision;
    if (anyApplied)
        ++m_ConfigValueRevision;
}

extern "C" BP_HOST_EXPORT bp_int32_t BP_CDECL BP_GetHostInterface(
    const char *interfaceId,
    bp_uint16_t majorVersion,
    const void **outInterface)
{
    if (!interfaceId || !outInterface)
        return BP_ERROR_INVALID_ARGUMENT;

    *outInterface = NULL;

    PlayerHostService *svc = PlayerHostService::GetActive();
    if (!svc)
        return BP_ERROR_NOT_READY;

    return svc->GetInterface(interfaceId, majorVersion, outInterface);
}

bp_int32_t BP_CDECL PlayerLifecycle::Register(void *owner, bp_int32_t (BP_CDECL *step)(void *),
                                              void (BP_CDECL *notify)(void *))
{
    if (!owner || !step || !notify) return BP_ERROR_INVALID_ARGUMENT;
    if (quarantined) return BP_ERROR_NOT_READY;
    const auto locked = Locked();
    if (locked != 1) return locked < 0 ? locked : BP_ERROR_NOT_READY;
    if (state.owner) return BP_ERROR_BUSY;
    state = {owner, step, notify, std::this_thread::get_id(), false, true};
    return BP_OK;
}
