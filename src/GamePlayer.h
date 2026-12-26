#ifndef PLAYER_GAMEPLAYER_H
#define PLAYER_GAMEPLAYER_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#ifdef WIN32_LEAN_AND_MEAN
#undef WIN32_LEAN_AND_MEAN
#endif

#include "CKAll.h"

#include "GameConfig.h"
#include "HostApi.h"

#if defined(_MSC_VER) && (_MSC_VER <= 1200)
typedef BOOL PLAYER_DIALOG_RESULT;
#else
typedef INT_PTR PLAYER_DIALOG_RESULT;
#endif

class CGameInfo;

class CGamePlayer
{
public:
    CGamePlayer();
    ~CGamePlayer();

    bool Init(const CGameConfig &config, HINSTANCE hInstance = NULL);
    bool Init(const CGameConfig &runtimeConfig, const CGameConfig &persistentConfig, HINSTANCE hInstance = NULL);
    bool Load(const char *filename = NULL);

    void Run();
    bool Update();
    void Process();
    void Render();
    void Shutdown();

    void Play();
    void Pause();
    void Reset();

    CGameConfig &GetConfig() { return m_Config; }
    CGameConfig &GetPersistentConfig() { return m_PersistentConfig; }
    CKContext *GetCKContext() const { return m_CKContext; }
    CKRenderContext *GetRenderContext() const { return m_RenderContext; }
    CKRenderManager *GetRenderManager() const { return m_RenderManager; }

    void SetLaunchMetadata(const char *originalCmdLine, const bool *cliOverridden, size_t flagCount);
    bool IsRestartRequested() const { return m_RestartRequested; }
    const std::string &GetRestartCommandLine() const { return m_RestartCmdLine; }
    PlayerHostService &GetHostService() { return m_HostService; }

private:
    class HostRuntimeAdapter;
    friend class HostRuntimeAdapter;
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

    bool InitWindow(HINSTANCE hInstance);
    void ShutdownWindow();

    bool InitEngine(HWND mainWindow);
    void ShutdownEngine();

    bool InitDriver();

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

    void ResizeWindow();

    int FindScreenMode(int width, int height, int bpp, int driver);
    bool GetDisplayMode(int &width, int &height, int &bpp, int driver, int screenMode);
    void SetDefaultValuesForDriver();
    void SyncPersistentDisplayConfig();
    void SyncPersistentWindowPosition();

    bool IsRenderFullscreen() const;
    bool GoFullscreen();
    bool StopFullscreen();
    void SetFullscreenDisplayMode();
    void RestoreDisplayMode();
    void SetFullscreenWindowStyle();
    void SetWindowedWindowStyle();

    bool ClipCursor();
    bool ReleaseCursorClip();

    bool OpenSetupDialog();
    bool OpenAboutDialog();

    void OnDestroy();
    void OnMove();
    void OnSize();
    void OnPaint();
    void OnClose();
    void OnActivateApp(bool active);
    void OnSetCursor();
    void OnGetMinMaxInfo(LPMINMAXINFO lpmmi);
    int OnSysKeyDown(UINT uKey);
    void OnClick(bool dblClk = false);
    int OnCommand(UINT id, UINT code);
    void OnExceptionCMO();
    void OnReturn();
    bool OnLoadCMO(const char *filename);
    void OnExitToSystem();
    void OnExitToTitle();
    int OnChangeScreenMode(int driver, int screenMode, bool persistChange = true);
    void OnGoFullscreen(bool persistChange = true);
    void OnStopFullscreen(bool persistChange = true);
    void OnSwitchFullscreen();

    LRESULT HandleMessage(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

    bool FillDriverList(HWND hWnd);
    bool FillScreenModeList(HWND hWnd, int driver);

    static bool RegisterMainWindowClass(HINSTANCE hInstance);
    static bool RegisterRenderWindowClass(HINSTANCE hInstance);
    static bool UnregisterMainWindowClass(HINSTANCE hInstance);
    static bool UnregisterRenderWindowClass(HINSTANCE hInstance);

    static LRESULT CALLBACK MainWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    static PLAYER_DIALOG_RESULT CALLBACK FullscreenSetupDlgProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
    static PLAYER_DIALOG_RESULT CALLBACK AboutDlgProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);

    int m_State;
    HINSTANCE m_hInstance;
    HACCEL m_hAccelTable;
    HWND m_MainWindow;
    HWND m_RenderWindow;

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
    CGameConfig m_Config;
    CGameConfig m_PersistentConfig;

    bool m_ShuttingDown;
    bool m_ModalDialogOpen;
    bool m_SuppressMoveNotify;
    bool m_RestartRequested;
    std::string m_OriginalCmdLine;
    std::string m_RestartCmdLine;
    bool m_CliOverridden[CGameConfig::eFieldCount];
    HostRuntimeAdapter *m_HostRuntime;
    PlayerHostService m_HostService;
};

#endif /* PLAYER_GAMEPLAYER_H */
