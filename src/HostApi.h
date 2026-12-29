#ifndef PLAYER_HOSTAPI_H
#define PLAYER_HOSTAPI_H

#include "BallancePlayer/HostApi.h"
#include "GameConfig.h"
#include "DriverMap.h"
#include "Installation.h"

struct PlayerHostSession
{
    PlayerInstallation installation;
    XFixedArray<XText, BP_PATH_EXECUTABLE + 1> paths;

    static PlayerHostSession &Active();
    static XText ExecutablePath();

    void Clear()
    {
        installation.Release();
        for (int i = 0; i <= BP_PATH_EXECUTABLE; ++i)
            paths[i].Clear();
    }
};

struct PlayerDisplayModeEntry
{
    int nativeModeIndex;
    int width;
    int height;
    int bpp;
    int refreshRate;
};

class IPlayerHostRuntime
{
public:
    virtual ~IPlayerHostRuntime() {}

    virtual CGameConfig &GetRuntimeConfig() = 0;
    virtual const CGameConfig &GetRuntimeConfig() const = 0;
    virtual CGameConfig &GetPersistentConfig() = 0;
    virtual const CGameConfig &GetPersistentConfig() const = 0;

    virtual void *GetMainWindowHandle() const = 0;
    virtual void *GetRenderWindowHandle() const = 0;
    virtual bool IsRenderFullscreen() const = 0;
    virtual bool IsWindowFocused() const = 0;
    virtual bool IsModalDialogOpen() const = 0;
    virtual bool IsRestartSupported() const = 0;
    virtual bool IsRestartScheduled() const = 0;
    virtual XText GetExecutablePath() const = 0;

    virtual int GetDriverCount() const = 0;
    virtual bool GetDriverInfo(int driverIndex, XText &outName, XText &outDesc,
                               int &outRawModeCount, unsigned int &outFlags) const = 0;
    virtual bool GetRawDisplayModes(int driverIndex, XBuffer<PlayerDisplayModeEntry> &outModes) const = 0;
    virtual bool GetDesktopSize(int &width, int &height) const = 0;
    virtual bool GetFullscreenSize(int &width, int &height) const = 0;
    bool ResolveMode(const CGameConfig &config, int driver, PlayerDisplayModeEntry &out,
                     bool nativeSize = false) const;

    virtual void ApplyVerbose(bool verbose) = 0;
    virtual void ApplyClipCursor(bool enabled) = 0;
    virtual void ApplyWindowedStyle() = 0;
    virtual bool ApplyWindowPosition(int x, int y, bool center, int &outActualX, int &outActualY) = 0;
    virtual bool ApplyDisplayTransition(int driver, const PlayerDisplayModeEntry *mode,
                                        bool changeFullscreen, bool targetFullscreen,
                                        XText &outError) = 0;
    virtual bool ScheduleRestart(bp_uint32_t restartFlags) = 0;
};

class PlayerHostService
{
public:
    PlayerHostService();
    ~PlayerHostService();

    void Attach(IPlayerHostRuntime *runtime, const bool *cliOverridden, size_t flagCount);
    DriverMap &Drivers() { return m_Drivers; }
    void CaptureStartupConfig(const CGameConfig &startupConfig);
    void RegisterActive();
    void BeginShutdown();
    void UnregisterActive();

    bool IsRegistered() const;
    bool IsShuttingDown() const { return m_ShuttingDown; }

    void NotifyConfigChanged();
    void WindowResized(int width, int height);
    void NotifyDisplayChanged(bool configAlsoChanged);
    bool SetUserFullscreen(bool fullscreen);
    bp_uint64_t ModeRevision() const { return m_ModeRevision; }
    void CommitWindowMode(bp_uint64_t revision);
    void CommitWindowMode() { CommitWindowMode(ModeRevision()); }
    void DrainPendingActions();

    // Direct invocation helpers (also backing BP_GetHostInterface)
    bp_int32_t GetInterface(const char *interfaceId, bp_uint16_t majorVersion, const void **outInterface);

    // Host interface methods
    bp_int32_t GetHostInfo(BP_HostInfo *outInfo);
    bp_int32_t GetPath(BP_PathKind kind, char *buffer, size_t capacity, size_t *outRequiredLength);
    bp_int32_t GetRestartState(BP_RestartState *outState);
    bp_int32_t RequestRestart(const BP_RestartRequest *request);

    // Config interface methods
    bp_int32_t GetRevisions(BP_ConfigRevisions *outRevisions);
    bp_int32_t GetCategoryCount(bp_uint32_t *outCount);
    bp_int32_t GetCategoryInfo(bp_uint32_t categoryIndex, BP_CategoryInfo *outInfo);
    bp_int32_t GetSettingCount(bp_uint32_t *outCount);
    bp_int32_t GetSettingSchema(bp_uint32_t settingIndex, BP_SettingSchema *outSchema);
    bp_int32_t FindSetting(const char *section, const char *key, bp_uint32_t *outSettingIndex);
    bp_int32_t GetChoiceInfo(bp_uint32_t settingIndex, bp_uint32_t choiceIndex, BP_SettingChoice *outChoice);
    bp_int32_t GetSettingState(bp_uint32_t settingIndex, BP_SettingState *outState);
    bp_int32_t ApplyEdits(const BP_ConfigApplyRequest *request, BP_ConfigApplyResult *outResult);
    bp_int32_t Save();
    bp_int32_t ResetDefaults(const char *section, bp_uint32_t applyFlags, BP_ConfigApplyResult *outResult);

    // Display interface methods
    bp_int32_t GetDisplayRevision(bp_uint64_t *outRevision);
    bp_int32_t GetDisplayState(BP_DisplayState *outState);
    bp_int32_t GetDriverCount(bp_uint32_t *outCount);
    bp_int32_t GetDriverInfo(bp_int32_t driverIndex, BP_DriverInfo *outInfo);
    bp_int32_t GetDisplayModeCount(bp_int32_t driverIndex, BP_DisplayModeFilter filter, bp_uint32_t *outCount);
    bp_int32_t GetDisplayModeInfo(bp_int32_t driverIndex, bp_uint32_t modeIndex,
                                  BP_DisplayModeFilter filter, BP_DisplayModeInfo *outInfo);
    bp_int32_t ApplyDisplay(const BP_DisplayApplyRequest *request, BP_DisplayApplyResult *outResult);

    static PlayerHostService *GetActive();

private:
    struct PendingActions
    {
        bool hasClipCursor;
        bool clipCursor;
        bool hasWindowStyle;
        bool hasWindowPos;
        int posX;
        int posY;
        bool centerWindow;
        bool persistPosition;
        bool borderless;
        bool hasDisplay;
        bool changeMode;
        int driver;
        int width;
        int height;
        int bpp;
        bool changeFullscreen;
        bool fullscreen;

        PendingActions()
            : hasClipCursor(false),
              clipCursor(false),
              hasWindowStyle(false),
              hasWindowPos(false),
              posX(0),
              posY(0),
              centerWindow(false),
              persistPosition(false),
              borderless(false),
              hasDisplay(false),
              changeMode(false),
              driver(0),
              width(0),
              height(0),
              bpp(0),
              changeFullscreen(false),
              fullscreen(false) {}
    };

    PlayerHostService(const PlayerHostService &);
    PlayerHostService &operator=(const PlayerHostService &);

    bp_int32_t ValidateCall() const;
    bool IsSettingRestartPending(bp_uint32_t settingIndex) const;
    bool IsSettingDeferredPending(bp_uint32_t settingIndex) const;
    bp_uint32_t CountRestartPendingSettings() const;
    bool SelectWindowMode(CGameConfig window, PlayerDisplayModeEntry &native) const;
    bool ResolveReturnMode(CGameConfig window, PlayerDisplayModeEntry &mode) const;
    bool DispatchDisplay(CGameConfig target, bool changeMode, bool changeFullscreen);
    bool ValidateDisplay(const CGameConfig &candidate, int driver, bool persist, bool live,
                         bool mode, bool fullscreen, PlayerDisplayModeEntry &out) const;
    bool ResolveSafeDefaultDisplay(int &driver, int &width, int &height, int &bpp) const;
    bool BuildFilteredModes(int driverIndex, BP_DisplayModeFilter filter,
                            XBuffer<PlayerDisplayModeEntry> &outModes) const;
    void ClearPendingActions();
    void SupersedeDisplay(bool mode, bool fullscreen);
    bool QueueDisplay(const CGameConfig &target, int driver, bool live, bool mode, bool fullscreen);
    void SaveDisplayPreference(const CGameConfig &candidate);
    bp_uint64_t m_ModeRevision = 0;
    bp_uint64_t m_FullscreenRevision = 0;
    bp_uint64_t m_PositionRevision = 0;

    IPlayerHostRuntime *m_Runtime;
    bp_uint32_t m_MainThreadId;
    bool m_ShuttingDown;
    bool m_HasStartupConfig;
    CGameConfig m_StartupConfig;
    DriverMap m_Drivers;
    int PersistentDriver() const;
    int m_ActiveDriver;
    PlayerDisplayModeEntry m_WindowBeforeFullscreen{};
    PlayerDisplayModeEntry m_FullscreenMode{};
    bool RefreshFullscreenMode();
    PlayerDisplayModeEntry ActiveMode() const;
    bool m_CliOverridden[CGameConfig::eFieldCount];
    bp_uint64_t m_SchemaRevision;
    bp_uint64_t m_ConfigValueRevision;
    bp_uint64_t m_DisplayRevision;
    PendingActions m_Pending;
    bp_int32_t m_LastDisplayApplyStatus;
    XText m_LastDisplayApplyMessage;
};

class CKTimeManager;
class CKContext;
void PlayerLifecycleResetForStartup(CKContext *context);
bool PlayerLifecycleCanStart();
bool PlayerLifecycleReady(CKTimeManager *clock = nullptr);
void PlayerLifecycleExit();
void PlayerLifecycleReleaseInstallation(PlayerInstallation &use);

#endif // PLAYER_HOSTAPI_H
