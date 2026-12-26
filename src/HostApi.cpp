#include "HostApi.h"
#include <windows.h>
#include "CKAll.h"
namespace PlayerLifecycle {
static struct Responsibility {
    void *owner;
    bp_int32_t (BP_CDECL *step)(void *);
    void (BP_CDECL *notify)(void *);
    DWORD main;
    bool exiting;
    bool waiting;
} state;
static bool quarantined = false;
bool CanStart() { return !quarantined; }
static bp_int32_t BP_CDECL Register(void *owner, bp_int32_t (BP_CDECL *step)(void *),
                                    void (BP_CDECL *notify)(void *));
static bp_int32_t BP_CDECL Complete(void *owner)
{
    if (!owner || state.owner != owner) return BP_ERROR_INVALID_ARGUMENT;
    if (state.main != GetCurrentThreadId()) return BP_ERROR_WRONG_THREAD;
    ZeroMemory(&state, sizeof(state));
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
    const bp_int32_t result = state.step(state.owner);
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
    if (!state.owner) {
        use.Release();
        return;
    }
    // Never call into a module after CKShutdown. Keep every lease until process exit.
    quarantined = true;
    // Deliberate process lifetime. A graphics fallback must not restart CK.
    use.Detach();
    ZeroMemory(&state, sizeof(state));
}
}

PlayerInstall::Use &PlayerInstall::ActiveUse()
{
    static PlayerInstall::Use use;
    return use;
}

#if defined(_MSC_VER) && _MSC_VER <= 1200
#pragma const_seg(".bphost")
#else
#pragma section(".bphost", read)
__declspec(allocate(".bphost"))
#endif
static const char kDescriptor[] =
    "{\"schemaVersion\":1,\"hostId\":\"player\",\"version\":\"" PLAYER_VERSION
    "\",\"runtime\":\"virtools\",\"os\":\"windows\",\"arch\":\"x86\","
    "\"hostApi\":{\"major\":1,\"minor\":0},\"capabilities\":{\"installationLock\":1,\"startupBarrier\":1,\"cleanup\":1,\"normalExit\":1}}";

#if defined(_MSC_VER) && _MSC_VER <= 1200
#pragma const_seg()
#endif
static const char *BP_CDECL GetCapabilities() { return kDescriptor; }
static bp_int32_t BP_CDECL HasInstallationLock()
{
    BP_HostInfo info = {0};
    info.StructSize = sizeof(info);
    PlayerHostService *service = PlayerHostService::GetActive();
    if (!service) return BP_ERROR_NOT_READY;
    bp_int32_t status = service->GetHostInfo(&info);
    if (status != BP_OK) return status;
    return PlayerInstall::ActiveUse() ? 1 : 0;
}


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
            "Set the requested render width in pixels.",
            BP_VALUE_INT, BP_SEMANTIC_DISPLAY_COUPLED,
            BP_SETTING_LIVE_APPLY | BP_SETTING_DEFERRED_APPLY | BP_SETTING_DISPLAY_COUPLED,
            PLAYER_DEFAULT_WIDTH, 0, 0, NULL, 0
        },
        {
            CGameConfig::eField_height, 1, "Graphics", "Height", "Height",
            "Set the requested render height in pixels.",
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
            GAMECONFIG_FIELDS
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
            GAMECONFIG_FIELDS
#undef X_BOOL
#undef X_INT
        default:
            return false;
        }
    }

    static std::string AcpToUtf8(const char *acpText)
    {
        if (!acpText || acpText[0] == '\0')
            return "";

        int wideLen = ::MultiByteToWideChar(CP_ACP, 0, acpText, -1, NULL, 0);
        if (wideLen <= 0)
            return std::string(acpText);

        std::vector<wchar_t> wideBuf(static_cast<size_t>(wideLen));
        if (::MultiByteToWideChar(CP_ACP, 0, acpText, -1, &wideBuf[0], wideLen) <= 0)
            return std::string(acpText);

        int utf8Len = ::WideCharToMultiByte(CP_UTF8, 0, &wideBuf[0], -1, NULL, 0, NULL, NULL);
        if (utf8Len <= 0)
            return std::string(acpText);

        std::vector<char> utf8Buf(static_cast<size_t>(utf8Len));
        if (::WideCharToMultiByte(CP_UTF8, 0, &wideBuf[0], -1, &utf8Buf[0], utf8Len, NULL, NULL) <= 0)
            return std::string(acpText);

        return std::string(&utf8Buf[0]);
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

        CopyFixedUtf8(buffer, capacity, outRequiredLength, utf8);
        return utf8.size() < capacity ? BP_OK : BP_ERROR_BUFFER_TOO_SMALL;
    }

    // Only the active service may receive calls through the static C tables.
#define BP_FORWARD(method, signature, args) \
    static bp_int32_t BP_CDECL Thunk_##method signature \
    { \
        PlayerHostService *svc = PlayerHostService::GetActive(); \
        return svc ? svc->method args : BP_ERROR_NOT_READY; \
    }

    BP_FORWARD(GetHostInfo, (BP_HostInfo *outInfo), (outInfo))
    BP_FORWARD(GetPath, (BP_PathKind kind, char *buffer, size_t capacity, size_t *outRequiredLength),
                        (kind, buffer, capacity, outRequiredLength))
    BP_FORWARD(GetRestartState, (BP_RestartState *outState), (outState))
    BP_FORWARD(RequestRestart, (const BP_RestartRequest *request), (request))

    BP_FORWARD(GetRevisions, (BP_ConfigRevisions *outRevisions), (outRevisions))
    BP_FORWARD(GetCategoryCount, (bp_uint32_t *outCount), (outCount))
    BP_FORWARD(GetCategoryInfo, (bp_uint32_t categoryIndex, BP_CategoryInfo *outInfo), (categoryIndex, outInfo))
    BP_FORWARD(GetSettingCount, (bp_uint32_t *outCount), (outCount))
    BP_FORWARD(GetSettingSchema, (bp_uint32_t settingIndex, BP_SettingSchema *outSchema),
                                 (settingIndex, outSchema))
    BP_FORWARD(FindSetting, (const char *section, const char *key, bp_uint32_t *outSettingIndex),
                            (section, key, outSettingIndex))
    BP_FORWARD(GetChoiceInfo, (bp_uint32_t settingIndex, bp_uint32_t choiceIndex, BP_SettingChoice *outChoice),
                              (settingIndex, choiceIndex, outChoice))
    BP_FORWARD(GetSettingState, (bp_uint32_t settingIndex, BP_SettingState *outState), (settingIndex, outState))
    BP_FORWARD(ApplyEdits, (const BP_ConfigApplyRequest *request, BP_ConfigApplyResult *outResult),
                           (request, outResult))
    BP_FORWARD(Save, (void), ())
    BP_FORWARD(ResetDefaults, (const char *section, bp_uint32_t applyFlags, BP_ConfigApplyResult *outResult),
                              (section, applyFlags, outResult))

    BP_FORWARD(GetDisplayRevision, (bp_uint64_t *outRevision), (outRevision))
    BP_FORWARD(GetDisplayState, (BP_DisplayState *outState), (outState))
    BP_FORWARD(GetDriverCount, (bp_uint32_t *outCount), (outCount))
    BP_FORWARD(GetDriverInfo, (bp_int32_t driverIndex, BP_DriverInfo *outInfo), (driverIndex, outInfo))
    BP_FORWARD(GetDisplayModeCount, (bp_int32_t driverIndex, BP_DisplayModeFilter filter, bp_uint32_t *outCount),
                                    (driverIndex, filter, outCount))
    BP_FORWARD(GetDisplayModeInfo, (bp_int32_t driverIndex, bp_uint32_t modeIndex,
                                    BP_DisplayModeFilter filter, BP_DisplayModeInfo *outInfo),
                                   (driverIndex, modeIndex, filter, outInfo))
    BP_FORWARD(ApplyDisplay, (const BP_DisplayApplyRequest *request, BP_DisplayApplyResult *outResult),
                             (request, outResult))

#undef BP_FORWARD

    static const BP_HostInterface g_HostInterface = {
        BP_IFACE_HEADER(BP_HostInterface, BP_HOST_INTERFACE_ID, BP_HOST_INTERFACE_MAJOR, BP_HOST_INTERFACE_MINOR),
        Thunk_GetHostInfo,
        Thunk_GetPath,
        Thunk_GetRestartState,
        Thunk_RequestRestart,
        GetCapabilities,
        HasInstallationLock, PlayerLifecycle::Register, PlayerLifecycle::Complete,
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
    : m_PositionRevision(0),
      m_Runtime(NULL),
      m_MainThreadId(0),
      m_ShuttingDown(false),
      m_InputPausedForFocus(false),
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
    m_InputPausedForFocus = false;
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
    m_HasStartupConfig = true;
    ++m_ConfigValueRevision;
}

void PlayerHostService::RegisterActive()
{
    m_MainThreadId = static_cast<bp_uint32_t>(::GetCurrentThreadId());
    m_ShuttingDown = false;
    g_ActiveService = this;
}

bp_int32_t PlayerHostService::BeginShutdown(bool saveConfig)
{
    m_ShuttingDown = true;
    ClearPendingActions();
    return saveConfig ? Save() : BP_OK;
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

void PlayerHostService::UpdateInputFocus(bool focused)
{
    if (!m_Runtime)
        return;
    const bool pause = !focused && !m_Runtime->GetRuntimeConfig().alwaysHandleInput;
    if (pause != m_InputPausedForFocus)
    {
        m_InputPausedForFocus = pause;
        m_Runtime->PauseInput(pause);
    }
}

void PlayerHostService::NotifyConfigChanged()
{
    ++m_ConfigValueRevision;
}

void PlayerHostService::NotifyDisplayChanged(bool configAlsoChanged)
{
    if (m_Runtime && m_Runtime->IsRenderFullscreen())
        m_ActiveDriver = m_Runtime->GetRuntimeConfig().driver;
    ++m_DisplayRevision;
    if (configAlsoChanged)
        ++m_ConfigValueRevision;
}

// Only supersede the affected fields, and only after validation and a
// successful save. An unrelated edit must not cancel a pending transition.
void PlayerHostService::SupersedeDisplay(bool mode, bool fullscreen)
{
    if (mode) m_Pending.changeMode = false;
    if (fullscreen) m_Pending.changeFullscreen = false;
    m_Pending.hasDisplay = m_Pending.changeMode || m_Pending.changeFullscreen;
}

// Merge only on the private copy. A disk edit can change one member of
// the display tuple even when the request edits an unrelated setting.
bp_int32_t PlayerHostService::PrepareCandidate(CGameConfig &candidate, std::string *path,
                                              bool checkMode, int *resolvedMode) const
{
    if (path)
    {
        if (!candidate.PrepareIniSave("", *path))
            return BP_ERROR_IO_FAILED;
        const CGameConfig &saved = m_Runtime->GetPersistentConfig();
        checkMode = checkMode || candidate.driver != saved.driver || candidate.width != saved.width ||
                    candidate.height != saved.height || candidate.bpp != saved.bpp;
    }
    if (checkMode || resolvedMode)
    {
        const int count = m_Runtime->GetDriverCount();
        if (candidate.driver < 0 || (count > 0 && candidate.driver >= count))
            return BP_ERROR_OUT_OF_RANGE;
        if (checkMode && count > 0)
        {
            const int mode = m_Runtime->FindScreenMode(candidate.width, candidate.height,
                                                       candidate.bpp, candidate.driver);
            if (mode < 0)
                return BP_ERROR_OUT_OF_RANGE;
            if (resolvedMode) *resolvedMode = mode;
        }
    }
    return BP_OK;
}

bool PlayerHostService::SavePersistent(CGameConfig &candidate, const std::string &path,
                                       bool *displayChanged, bool *valuesChanged)
{
    if (!candidate.WritePreparedIni(path.c_str()))
        return false;

    CGameConfig &previous = m_Runtime->GetPersistentConfig();
    bool mode = false, fullscreen = false, position = false;
    for (int i = 0; i < CGameConfig::eFieldCount; ++i)
    {
        const CGameConfig::FieldIndex field = static_cast<CGameConfig::FieldIndex>(i);
        if (ValuesEqual(ReadFieldFromConfig(previous, field), ReadFieldFromConfig(candidate, field)))
            continue;

        if (valuesChanged) *valuesChanged = true;
        if (IsDisplayCoupledField(field)) mode = true;
        if (field == CGameConfig::eField_fullscreen) fullscreen = true;
        if (field == CGameConfig::eField_posX || field == CGameConfig::eField_posY) position = true;
        if (field == CGameConfig::eField_borderless) m_Pending.hasWindowStyle = false;
        if (field == CGameConfig::eField_clipCursor) m_Pending.hasClipCursor = false;
    }
    if (mode || fullscreen)
    {
        SupersedeDisplay(mode, fullscreen);
        if (displayChanged) *displayChanged = true;
    }
    if (position)
    {
        ++m_PositionRevision;
        m_Pending.hasWindowPos = false;
    }
    previous = candidate;
    return true;
}

void PlayerHostService::ClearPendingActions()
{
    m_Pending = PendingActions();
}

bp_int32_t PlayerHostService::ValidateCall() const
{
    if (!m_Runtime)
        return BP_ERROR_NOT_READY;
    if (m_MainThreadId != 0 && static_cast<bp_uint32_t>(::GetCurrentThreadId()) != m_MainThreadId)
        return BP_ERROR_WRONG_THREAD;
    return BP_OK;
}

bool PlayerHostService::TargetFullscreen() const
{
    return m_Pending.changeFullscreen ? m_Pending.fullscreen : m_Runtime->GetRuntimeConfig().fullscreen;
}

// Only a live mode change selects a new device. A fullscreen toggle by
// itself uses the current runtime selection, never a stale queue entry.
int PlayerHostService::DispatchDriver() const
{
    if (!TargetFullscreen()) return m_ActiveDriver;
    if (m_Pending.changeMode) return m_Pending.driver;
    if (m_Pending.changeFullscreen && !m_Runtime->IsRenderFullscreen())
        return m_Runtime->GetRuntimeConfig().driver;
    return m_ActiveDriver;
}

bool PlayerHostService::IsSettingRestartPending(bp_uint32_t settingIndex) const
{
    if (!m_Runtime || !m_HasStartupConfig || settingIndex >= g_SettingCount)
        return false;

    const SettingDef &def = g_Settings[settingIndex];
    const CGameConfig &persistent = m_Runtime->GetPersistentConfig();

    if (def.fieldIndex == CGameConfig::eField_driver)
        return persistent.driver != DispatchDriver();

    if (def.fieldIndex == CGameConfig::eField_bpp)
        return persistent.bpp != m_StartupConfig.bpp;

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

bool PlayerHostService::ResolveSafeDefaultDisplay(int &driver, int &width, int &height, int &bpp) const
{
    driver = 0;
    width = PLAYER_DEFAULT_WIDTH;
    height = PLAYER_DEFAULT_HEIGHT;
    bpp = PLAYER_DEFAULT_BPP;

    if (!m_Runtime || m_Runtime->GetDriverCount() <= 0)
        return true;

    if (m_Runtime->FindScreenMode(width, height, bpp, driver) >= 0)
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

    if (kind == BP_PATH_ROOT && !PlayerInstall::ActiveUse().gameRoot.empty())
    {
        return CopyPathUtf8(PlayerInstall::ActiveUse().gameRoot, buffer, capacity, outRequiredLength);
    }
    std::string acpPath;
    if (kind == BP_PATH_EXECUTABLE)
    {
        acpPath = m_Runtime->GetExecutablePath();
    }
    else if (kind >= BP_PATH_CONFIG && kind <= BP_PATH_DATA)
    {
        const char *p = m_Runtime->GetRuntimeConfig().GetPath(static_cast<PathCategory>(kind));
        if (!p)
            return BP_ERROR_NOT_FOUND;
        acpPath = p;
    }
    else
    {
        return BP_ERROR_NOT_FOUND;
    }

    return CopyPathUtf8(AcpToUtf8(acpPath.c_str()), buffer, capacity, outRequiredLength);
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
    outState->RuntimeValue = ReadFieldFromConfig(m_Runtime->GetRuntimeConfig(), def.fieldIndex);
    outState->PersistentValue = ReadFieldFromConfig(m_Runtime->GetPersistentConfig(), def.fieldIndex);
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
    bool touchedDisplayCoupled = false;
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
            BP_SettingValue currentVal = ReadFieldFromConfig(m_Runtime->GetPersistentConfig(), def.fieldIndex);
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
        resolvedIndices.push_back(idx);

        if (IsDisplayCoupledField(def.fieldIndex))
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

    std::string path;
    status = PrepareCandidate(candidatePersistent, shouldPersist ? &path : NULL, touchedDisplayCoupled);
    if (status != BP_OK)
        return status;

    if ((request->Flags & BP_APPLY_VALIDATE_ONLY) != 0)
        return BP_OK;

    const bool shouldLive = (request->Flags & BP_APPLY_NO_LIVE) == 0 && !m_ShuttingDown;
    if (!shouldLive && !shouldPersist)
        return BP_OK;
    bool displayChanged = touchedDisplayCoupled || touchedFullscreen;
    if (shouldPersist && !SavePersistent(candidatePersistent, path, &displayChanged))
        return BP_ERROR_IO_FAILED;

    if (touchedWindowPos)
    {
        ++m_PositionRevision;
        m_Pending.hasWindowPos = false;
    }
    if (touchedWindowStyle) m_Pending.hasWindowStyle = false;
    if (touchedClipCursor) m_Pending.hasClipCursor = false;
    SupersedeDisplay(touchedDisplayCoupled, touchedFullscreen);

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
            UpdateInputFocus(m_Runtime->IsWindowFocused());
            m_CliOverridden[CGameConfig::eField_alwaysHandleInput] = false;
            ++liveCount;
        }

        if (touchedClipCursor)
        {
            m_Pending.hasClipCursor = true;
            m_Pending.clipCursor = candidatePersistent.clipCursor;
            ++deferredCount;
        }

        if (touchedWindowStyle)
        {
            m_Pending.borderless = candidatePersistent.borderless;
            m_Pending.hasWindowStyle = true;
            ++deferredCount;
        }

        if (touchedWindowPos)
        {
            const bool center = (candidatePersistent.posX == BP_WINDOW_COORD_AUTO ||
                                 candidatePersistent.posY == BP_WINDOW_COORD_AUTO);
            m_Pending.persistPosition = shouldPersist;
            m_Pending.hasWindowPos = true;
            m_Pending.posX = candidatePersistent.posX;
            m_Pending.posY = candidatePersistent.posY;
            m_Pending.centerWindow = center;
            ++deferredCount;
        }

        if (touchedDisplayCoupled || touchedFullscreen)
        {
            m_Pending.hasDisplay = true;
            if (touchedDisplayCoupled)
            {
                m_Pending.changeMode = true;
                m_Pending.driver = candidatePersistent.driver;
                m_Pending.width = candidatePersistent.width;
                m_Pending.height = candidatePersistent.height;
                m_Pending.bpp = candidatePersistent.bpp;
            }
            if (touchedFullscreen)
            {
                m_Pending.changeFullscreen = true;
                m_Pending.fullscreen = candidatePersistent.fullscreen;
            }
            ++deferredCount;
        }
    }

    ++m_ConfigValueRevision;
    if (displayChanged)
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
    CGameConfig candidate = m_Runtime->GetPersistentConfig();
    bool displayChanged = false;
    bool valuesChanged = false;
    std::string path;
    status = PrepareCandidate(candidate, &path, false);
    if (status != BP_OK)
        return status;
    if (!SavePersistent(candidate, path, &displayChanged, &valuesChanged))
        return BP_ERROR_IO_FAILED;
    if (valuesChanged) ++m_ConfigValueRevision;
    if (displayChanged) ++m_DisplayRevision;
    return BP_OK;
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

// Keep the actual refresh rate when the cached index still matches. After
// re-enumeration, resolve the live dimensions against the same snapshot.
int PlayerHostService::ActiveScreenMode(const std::vector<PlayerDisplayModeEntry> &modes, int *refreshRate) const
{
    const CGameConfig &live = m_Runtime->GetRuntimeConfig();
    const PlayerDisplayModeEntry *best = NULL;
    for (size_t i = 0; i < modes.size(); ++i)
    {
        const PlayerDisplayModeEntry &mode = modes[i];
        if (mode.width != live.width || mode.height != live.height || mode.bpp != live.bpp)
            continue;
        if (live.driver == m_ActiveDriver && mode.nativeModeIndex == live.screenMode)
        {
            best = &mode;
            break;
        }
        if (!best || mode.refreshRate > best->refreshRate)
            best = &mode;
    }
    if (refreshRate) *refreshRate = best ? best->refreshRate : 0;
    return best ? best->nativeModeIndex : -1;
}

bp_int32_t PlayerHostService::GetDisplayState(BP_DisplayState *outState)
{
    bp_int32_t status = ValidateCall();
    if (status != BP_OK)
        return status;
    if (!outState || outState->StructSize < BP_DISPLAY_STATE_1_0_SIZE)
        return BP_ERROR_INVALID_ARGUMENT;

    const CGameConfig &runtimeCfg = m_Runtime->GetRuntimeConfig();
    const CGameConfig &persistentCfg = m_Runtime->GetPersistentConfig();

    std::vector<PlayerDisplayModeEntry> rawModes;
    int refreshRate = 0;
    const int activeMode = m_Runtime->GetRawDisplayModes(m_ActiveDriver, rawModes)
        ? ActiveScreenMode(rawModes, &refreshRate) : -1;

    outState->Reserved0 = 0;
    outState->Revision = m_DisplayRevision;
    outState->Driver = m_ActiveDriver;
    outState->PersistentDriver = persistentCfg.driver;
    outState->NativeScreenMode = activeMode;
    outState->Width = runtimeCfg.width;
    outState->Height = runtimeCfg.height;
    outState->Bpp = runtimeCfg.bpp;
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
    CopyFixedUtf8(outInfo->Name, sizeof(outInfo->Name), &outInfo->NameLength, AcpToUtf8(name.c_str()));
    CopyFixedUtf8(outInfo->Description, sizeof(outInfo->Description), &outInfo->DescriptionLength, AcpToUtf8(desc.c_str()));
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
    const CGameConfig &live = m_Runtime->GetRuntimeConfig();

    bp_uint32_t flags = BP_DISPLAY_MODE_NONE;
    if (m.width * 3 != m.height * 4)
        flags |= BP_DISPLAY_MODE_WIDESCREEN;
    if (m.width > 1600)
        flags |= BP_DISPLAY_MODE_HIGH_RES;
    if (driverIndex == m_ActiveDriver && m.width == live.width &&
        m.height == live.height && m.bpp == live.bpp &&
        (filter == BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ || m.nativeModeIndex == ActiveScreenMode(modes)))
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
    CGameConfig persistent = shouldPersist ? m_Runtime->GetPersistentConfig() : m_Runtime->GetRuntimeConfig();
    const bool hasDriver = (request->FieldMask & BP_DISPLAY_FIELD_DRIVER) != 0;
    const bool hasMode = (request->FieldMask & BP_DISPLAY_FIELD_MODE) != 0;
    const bool hasFullscreen = (request->FieldMask & BP_DISPLAY_FIELD_FULLSCREEN) != 0;

    if (hasDriver)
        persistent.driver = request->Driver;
    if (hasMode)
    {
        persistent.width = request->Width;
        persistent.height = request->Height;
        persistent.bpp = request->Bpp;
    }
    if (hasFullscreen)
        persistent.fullscreen = request->FullScreen != 0;

    std::string path;
    int resolvedMode = m_Runtime->GetRuntimeConfig().screenMode;
    status = PrepareCandidate(persistent, shouldPersist && request->FieldMask != BP_DISPLAY_FIELD_NONE ? &path : NULL,
                              hasDriver || hasMode, &resolvedMode);
    if (status != BP_OK)
        return status;

    if (outResult)
    {
        outResult->ResolvedNativeModeIndex = resolvedMode;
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
        if (!SavePersistent(persistent, path))
            return BP_ERROR_IO_FAILED;
    }
    else if ((request->ApplyFlags & BP_APPLY_NO_LIVE) != 0 || m_ShuttingDown)
        return BP_OK;

    SupersedeDisplay(hasDriver || hasMode, hasFullscreen);
    bool deferred = false;
    if ((request->ApplyFlags & BP_APPLY_NO_LIVE) == 0 && !m_ShuttingDown)
    {
        m_Pending.hasDisplay = true;
        if (hasDriver || hasMode)
        {
            m_Pending.changeMode = true;
            m_Pending.driver = persistent.driver;
            m_Pending.width = persistent.width;
            m_Pending.height = persistent.height;
            m_Pending.bpp = persistent.bpp;
        }
        if (hasFullscreen)
        {
            m_Pending.changeFullscreen = true;
            m_Pending.fullscreen = persistent.fullscreen;
        }
        deferred = true;
    }

    ++m_DisplayRevision;
    ++m_ConfigValueRevision;

    const bool driverNeedsRestart = persistent.driver != DispatchDriver();
    const bool bppNeedsRestart = m_HasStartupConfig && (persistent.bpp != m_StartupConfig.bpp);

    if (outResult)
    {
        outResult->ResolvedNativeModeIndex = resolvedMode;
        outResult->NewDisplayRevision = m_DisplayRevision;
        outResult->NewConfigRevision = m_ConfigValueRevision;
        outResult->Deferred = deferred ? 1 : 0;
        outResult->SavedToDisk = shouldPersist ? 1 : 0;
        outResult->RestartRequired = (driverNeedsRestart || bppNeedsRestart) ? 1 : 0;
        outResult->Reserved0 = 0;
    }

    return BP_OK;
}

void PlayerHostService::DrainPendingActions()
{
    if (!m_Runtime || m_ShuttingDown || m_Runtime->IsModalDialogOpen())
        return;

    bool anyApplied = false;
    bool displayStateChanged = false;

    if (m_Pending.hasDisplay)
    {
        const bool targetFs = TargetFullscreen();

        // Defer entering fullscreen while window is unfocused (Alt+Tab).
        if (targetFs && !m_Runtime->IsWindowFocused())
        {
            // Keep m_Pending.hasDisplay queued until focus returns.
        }
        else
        {
            // A windowed request can save a new driver, but the existing
            // device still owns the window. Never reuse another driver's
            // native index. A mode unique to that driver waits for restart.
            const int driver = DispatchDriver();
            // Even the same driver can enumerate modes in a different order.
            const int screenMode = m_Pending.changeMode
                ? m_Runtime->FindScreenMode(m_Pending.width, m_Pending.height, m_Pending.bpp, driver)
                : -1;
            const bool requestedDriver = driver == m_Pending.driver;
            const bool modeLost = m_Pending.changeMode && requestedDriver && screenMode < 0;
            const bool changeMode = m_Pending.changeMode && screenMode >= 0;
            const bool changeFullscreen = m_Pending.changeFullscreen;
            const bool fullscreen = m_Pending.fullscreen;

            m_Pending.hasDisplay = false;
            m_Pending.changeMode = false;
            m_Pending.changeFullscreen = false;

            bool modeApplied = false;
            std::string errorMessage;
            if (modeLost)
            {
                m_LastDisplayApplyStatus = BP_ERROR_OUT_OF_RANGE;
                m_LastDisplayApplyMessage = "The requested display mode is no longer available.";
            }
            else if ((!changeMode && !changeFullscreen) ||
                     m_Runtime->ApplyDisplayTransition(changeMode, driver, screenMode,
                                                       changeFullscreen, fullscreen, modeApplied, errorMessage))
            {
                if (changeFullscreen)
                    m_CliOverridden[CGameConfig::eField_fullscreen] = false;
                m_LastDisplayApplyStatus = BP_OK;
                m_LastDisplayApplyMessage.erase();
                if (m_Runtime->IsRenderFullscreen())
                    m_ActiveDriver = m_Runtime->GetRuntimeConfig().driver;
            }
            else
            {
                m_LastDisplayApplyStatus = BP_ERROR_INTERNAL;
                m_LastDisplayApplyMessage = errorMessage.empty()
                    ? "Failed to apply display configuration."
                    : errorMessage;
            }
            // Mode selection can succeed even if the subsequent fullscreen switch fails.
            if (modeApplied)
            {
                if (requestedDriver)
                    m_CliOverridden[CGameConfig::eField_driver] = false;
                m_CliOverridden[CGameConfig::eField_width] = false;
                m_CliOverridden[CGameConfig::eField_height] = false;
                m_CliOverridden[CGameConfig::eField_bpp] = false;
            }
            displayStateChanged = true;
            anyApplied = true;
        }
    }

    if (m_Pending.hasWindowStyle)
    {
        m_Pending.hasWindowStyle = false;
        m_Runtime->GetRuntimeConfig().borderless = m_Pending.borderless;
        m_CliOverridden[CGameConfig::eField_borderless] = false;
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
        const bp_uint64_t revision = m_PositionRevision;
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
                m_CliOverridden[CGameConfig::eField_posX] = false;
                m_CliOverridden[CGameConfig::eField_posY] = false;
                // A window operation can deliver messages synchronously. Never
                // write its result over a newer request, or persist a live preview.
                if (persist && revision == m_PositionRevision &&
                    persistentCfg.posX == reqX && persistentCfg.posY == reqY &&
                    (actualX != reqX || actualY != reqY))
                {
                    CGameConfig adjusted = persistentCfg;
                    adjusted.posX = actualX;
                    adjusted.posY = actualY;
                    std::string path;
                    if (PrepareCandidate(adjusted, &path, false) == BP_OK)
                        SavePersistent(adjusted, path, &displayStateChanged);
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
        m_CliOverridden[CGameConfig::eField_clipCursor] = false;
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
    const bp_int32_t locked = HasInstallationLock();
    if (locked != 1) return locked < 0 ? locked : BP_ERROR_NOT_READY;
    if (state.owner) return BP_ERROR_BUSY;
    state.owner = owner;
    state.step = step;
    state.notify = notify;
    state.main = GetCurrentThreadId();
    state.exiting = false;
    state.waiting = true;
    return BP_OK;
}
