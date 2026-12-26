#ifndef PLAYER_GAMEPLAYER_H
#define PLAYER_GAMEPLAYER_H

#include "CKAll.h"

#include "GameConfig.h"
#include "HostApi.h"
#include <memory>
#include "XString.h"

struct SDL_Window;

class CGameInfo;
class InterfaceManager;
struct TTPlayerCommand;

class CGamePlayer
{
public:
    CGamePlayer();
    ~CGamePlayer();

    bool Init(const CGameConfig &config);
    bool Init(const CGameConfig &runtimeConfig, const CGameConfig &persistentConfig, const bool *cli = nullptr);
    bool Load(const char *filename = NULL);

    void Run();
    bool Update();
    void Process();
    void Render();
    void Shutdown();
    const char *GetStartupError() const { return m_StartupError.CStr(); }

    void Play();
    void Pause();
    void Reset();

    CGameConfig &GetConfig() { return m_Config; }
    CGameConfig &GetPersistentConfig() { return m_PersistentConfig; }
    CKContext *GetCKContext() const { return m_CKContext; }
    CKRenderContext *GetRenderContext() const { return m_RenderContext; }
    CKRenderManager *GetRenderManager() const { return m_RenderManager; }

private:
    enum PlayerState
    {
        eInitial = 0,
        eReady,
        ePlaying,
        ePaused,
        eFocusLost,
    };

    CGamePlayer(const CGamePlayer &);
    CGamePlayer &operator=(const CGamePlayer &);

    enum class Startup { Ready, Failed, NoDriver, NoContext, NumericGL };
    Startup StartGraphics(bool glWindow);
    bool InitWindow(bool glWindow);
    void ShutdownWindow();

    bool InitEngine(WIN_HANDLE mainWindow);
    void ShutdownEngine();

    Startup InitDriver(bool glWindow);

    bool FinishLoad(const char *filename, const char *resolvedFile);
    void ReportMissingGuids(CKFile *file, const char *resolvedFile);

    bool InitPlugins(CKPluginManager *pluginManager);
    bool LoadRenderEngines(CKPluginManager *pluginManager);
    bool LoadManagers(CKPluginManager *pluginManager);
    bool LoadBuildingBlocks(CKPluginManager *pluginManager);
    bool LoadPlugins(CKPluginManager *pluginManager);
    bool UnloadPlugins(CKPluginManager *pluginManager, CK_PLUGIN_TYPE type, CKGUID guid);

    int FindRenderEngine(CKPluginManager *pluginManager);

    bool SetupManagers();
    bool SetupPaths();
    void DrainPlayerCommands();
    int ExecutePlayerCommand(InterfaceManager *manager, const TTPlayerCommand &command);

    void ResizeWindow();

    bool GetDisplayMode(int &width, int &height, int &bpp, int driver, int screenMode);
    void SetDefaultValuesForDriver();
    void SyncPersistentWindowPosition();

    bool IsRenderFullscreen() const;
    bool GoFullscreen();
    bool StopFullscreen();
    void RestoreDisplayMode();
    void SetWindowedWindowStyle();

    bool ClipCursor();
    bool ReleaseCursorClip();

    bool OpenSetupDialog();

    void OnDestroy();
    void OnMove();
    void OnSize();
    void OnPaint();
    void OnClose();
    void OnActivateApp(bool active);
    void OnClick(bool dblClk = false);
    void OnExceptionCMO();
    void OnReturn();
    bool OnLoadCMO(const char *filename);
    void OnExitToSystem();
    void OnExitToTitle();
    int OnChangeScreenMode(int driver, int screenMode, const PlayerDisplayModeEntry *request = nullptr);
    void OnGoFullscreen();
    void OnStopFullscreen();
    void OnSwitchFullscreen();

    static int HandlePlayerCommand(InterfaceManager *manager, const TTPlayerCommand &command, void *userData);

    int m_State;
    WIN_HANDLE m_MainWindow;
    WIN_HANDLE m_RenderWindow;
    SDL_Window *m_SdlWindow;

    CKContext *m_CKContext;
    CKRenderContext *m_RenderContext;
    CKRenderManager *m_RenderManager;
    CKMessageManager *m_MessageManager;
    CKTimeManager *m_TimeManager;
    CKAttributeManager *m_AttributeManager;
    CKInputManager *m_InputManager;

    CKMessageType m_MsgClick;
    CKMessageType m_MsgDoubleClick;

    CGameInfo *m_GameInfo;
    float m_MenuScale = 0;
    bool m_AltEnterShortcutDown;
    bool m_AltF4ShortcutDown;
    class HostRuntimeAdapter;
    std::unique_ptr<HostRuntimeAdapter> m_HostRuntime;
    PlayerHostService m_HostService;
    bool m_CliOverrides[CGameConfig::eFieldCount] = {};
    CGameConfig m_Config;
    CGameConfig m_PersistentConfig;
    XString m_StartupError;
    bool m_VideoInitialized = false;
};

#endif /* PLAYER_GAMEPLAYER_H */
