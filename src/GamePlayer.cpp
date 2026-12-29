#include "GamePlayer.h"
#include "WindowSize.h"
#include "HostApi.h"
#include "Hotfix.h"
#include "PlayerOptions.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdexcept>

#include <SDL3/SDL.h>
#include <SDL3/SDL_video.h>

#ifdef BALLANCE_STATIC_MODULES
#include "StaticPlugins.h"
#endif
#include "Logger.h"
#include "PlayerSdlShortcuts.h"
#include "Utils.h"
#include "UserLayout.h"
#include "InterfaceManager.h"
#include "VxUserConfig.h"

#define ARRAY_NUM(Array) \
    (sizeof(Array) / sizeof(Array[0]))

static CKSTRING ToCKString(const char *value)
{
    return const_cast<CKSTRING>(value);
}

static int AsciiICompare(const char *lhs, const char *rhs)
{
    if (!lhs || !rhs)
        return lhs == rhs ? 0 : (lhs ? 1 : -1);
    while (*lhs && *rhs)
    {
        int lc = tolower(static_cast<unsigned char>(*lhs));
        int rc = tolower(static_cast<unsigned char>(*rhs));
        if (lc != rc)
            return lc - rc;
        ++lhs;
        ++rhs;
    }
    return tolower(static_cast<unsigned char>(*lhs)) - tolower(static_cast<unsigned char>(*rhs));
}

static bool IsDefaultRenderEngineDll(const char *dllPath)
{
    if (!dllPath || !*dllPath)
        return false;

    const char *name = utils::FindLastPathSeparator(dllPath);
    name = name ? name + 1 : dllPath;

    XString filename = name;
    XWORD extension = filename.RFind('.');
    if (extension != XString::NOTFOUND)
        filename.Cut(extension, filename.Length() - extension);

    name = filename.CStr();
    if (strlen(name) >= 3 &&
        tolower(static_cast<unsigned char>(name[0])) == 'l' &&
        tolower(static_cast<unsigned char>(name[1])) == 'i' &&
        tolower(static_cast<unsigned char>(name[2])) == 'b')
        name += 3;

    return AsciiICompare(name, "CK2_3D") == 0;
}

static bool ResolveRuntimePath(const CGameConfig &config, PathCategory category, XString &resolvedPath, bool trailing = false)
{
    return config.ResolvePath(category, resolvedPath, trailing);
}

static bool GetExecutableDirectory(XString &path)
{
    path = utils::GetExecutableDirectory();
    if (path.IsEmpty())
        return false;
    return true;
}

static bool ParsePluginsFromExecutableDirectory(CKPluginManager *pluginManager)
{
    XString path;
    if (!pluginManager || !GetExecutableDirectory(path))
        return false;

    if (!utils::DirectoryExists(path.CStr()))
        return false;

    pluginManager->ParsePlugins(ToCKString(path.CStr()));
    return true;
}

// The macOS app and AppImage load additional modules from the writable game folder.
static void ParseGameFolderModules(const CGameConfig &config, CKPluginManager *pluginManager, const char *folder)
{
    XString root;
    if (!userlayout::UsesUserData(config.GetRuntimeBasePath()) ||
        !ResolveRuntimePath(config, eRootPath, root, true))
        return;

    const XString path = utils::JoinPath(root.CStr(), folder, true);
    if (!utils::DirectoryExists(path.CStr()))
        return;

    CLogger::Get().Debug("Loading %s from %s", folder, path.CStr());
    pluginManager->ParsePlugins(ToCKString(path.CStr()));
}

static bool AddPathIfMissing(CKPathManager *pathManager, int category, const char *path)
{
    if (!pathManager || !path || !*path)
        return false;

    XString ckPath = path;
    if (pathManager->GetPathIndex(category, ckPath) >= 0)
        return true;

    return pathManager->AddPath(category, ckPath) >= 0;
}

static void AddDirectoryPathIfExists(CKPathManager *pathManager, int category, const char *basePath, const char *relativePath)
{
    XString path = utils::JoinPath(basePath, relativePath, true);
    if (path.IsEmpty())
        return;
    if (utils::DirectoryExists(path.CStr()))
        AddPathIfMissing(pathManager, category, path.CStr());
}

static void RegisterCompositionPaths(CKPathManager *pathManager, const char *resolvedFile)
{
    XString compositionDir = utils::GetFileDirectory(resolvedFile, true);
    if (compositionDir.IsEmpty())
        return;

    AddPathIfMissing(pathManager, DATA_PATH_IDX, compositionDir.CStr());
    AddDirectoryPathIfExists(pathManager, DATA_PATH_IDX, compositionDir.CStr(), "3D Entities");

    AddPathIfMissing(pathManager, SOUND_PATH_IDX, compositionDir.CStr());
    AddDirectoryPathIfExists(pathManager, SOUND_PATH_IDX, compositionDir.CStr(), "Sounds");
    AddDirectoryPathIfExists(pathManager, SOUND_PATH_IDX, compositionDir.CStr(), "Sounds_low");

    AddPathIfMissing(pathManager, BITMAP_PATH_IDX, compositionDir.CStr());
    AddDirectoryPathIfExists(pathManager, BITMAP_PATH_IDX, compositionDir.CStr(), "Textures");
}

static bool SetCompositionEnvironment(const char *resolvedFile)
{
    XString compositionDir = utils::GetFileDirectory(resolvedFile, true);
    if (compositionDir.IsEmpty())
        return false;

#if defined(_WIN32)
    if (_putenv_s("Gravity", compositionDir.CStr()) != 0)
        return false;
#else
    if (setenv("Gravity", compositionDir.CStr(), 1) != 0)
        return false;
#endif

    return true;
}

static void ConfigureSdlVideoDriver()
{
#if defined(__linux__)
    SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "x11,wayland", SDL_HINT_DEFAULT);
#endif
}

static bool GetWindowPixelSize(SDL_Window *sdlWindow, WIN_HANDLE mainWindow,
                               int fallbackWidth, int fallbackHeight,
                               int &outWidth, int &outHeight)
{
    outWidth = fallbackWidth;
    outHeight = fallbackHeight;
    if (sdlWindow)
    {
        int pixelWidth = 0;
        int pixelHeight = 0;
        if (SDL_GetWindowSizeInPixels(sdlWindow, &pixelWidth, &pixelHeight) &&
            pixelWidth > 0 && pixelHeight > 0)
        {
            outWidth = pixelWidth;
            outHeight = pixelHeight;
            return true;
        }
    }
    if (mainWindow)
    {
        CKRECT rc;
        if (VxGetClientRect(mainWindow, &rc) && rc.right > rc.left && rc.bottom > rc.top)
        {
            outWidth = rc.right - rc.left;
            outHeight = rc.bottom - rc.top;
            return true;
        }
    }
    return outWidth > 0 && outHeight > 0;
}

class CGamePlayer::HostRuntimeAdapter : public IPlayerHostRuntime
{
public:
    explicit HostRuntimeAdapter(CGamePlayer *owner) : m_Owner(owner) {}

    virtual CGameConfig &GetRuntimeConfig() { return m_Owner->m_Config; }
    virtual const CGameConfig &GetRuntimeConfig() const { return m_Owner->m_Config; }
    virtual CGameConfig &GetPersistentConfig() { return m_Owner->m_PersistentConfig; }
    virtual const CGameConfig &GetPersistentConfig() const { return m_Owner->m_PersistentConfig; }

    void *GetMainWindowHandle() const override { return m_Owner->m_MainWindow; }
    void *GetRenderWindowHandle() const override { return m_Owner->m_RenderWindow ? m_Owner->m_RenderWindow : m_Owner->m_MainWindow; }
    bool IsRenderFullscreen() const override { return m_Owner->IsRenderFullscreen(); }
    bool IsWindowFocused() const override { return SDL_GetWindowFlags(m_Owner->m_SdlWindow) & SDL_WINDOW_INPUT_FOCUS; }
    bool IsModalDialogOpen() const override { return false; }
    bool IsRestartSupported() const override { return false; }
    bool IsRestartScheduled() const override { return false; }
    XText GetExecutablePath() const override { return PlayerHostSession::Active().paths[BP_PATH_EXECUTABLE]; }

    virtual int GetDriverCount() const
    {
        if (!m_Owner->m_RenderManager)
            return 0;
        return m_Owner->m_RenderManager->GetRenderDriverCount();
    }

    virtual bool GetDriverInfo(int driverIndex, XText &outName, XText &outDesc,
                               int &outRawModeCount, unsigned int &outFlags) const
    {
        if (!m_Owner->m_RenderManager)
            return false;
        VxDriverDesc *drDesc = m_Owner->m_RenderManager->GetRenderDriverDescription(driverIndex);
        if (!drDesc)
            return false;
#if CKVERSION == 0x13022002
        outName = drDesc->DriverName;
        outDesc = drDesc->DriverDesc;
        outRawModeCount = drDesc->DisplayModeCount;
#else
        outName = drDesc->DriverName.CStr();
        outDesc = drDesc->DriverDesc.CStr();
        outRawModeCount = drDesc->DisplayModes.Size();
#endif
        outFlags = drDesc->IsHardware ? 1u : 0u;
        return true;
    }

    virtual bool GetRawDisplayModes(int driverIndex, XBuffer<PlayerDisplayModeEntry> &outModes) const
    {
        outModes.Clear();
        if (!m_Owner->m_RenderManager)
            return false;
        VxDriverDesc *drDesc = m_Owner->m_RenderManager->GetRenderDriverDescription(driverIndex);
        if (!drDesc)
            return false;
#if CKVERSION == 0x13022002
        VxDisplayMode *dm = drDesc->DisplayModes;
        const int dmCount = drDesc->DisplayModeCount;
        if (!dm || dmCount <= 0)
            return true;
#else
        const VxDisplayMode *dm = drDesc->DisplayModes;
        const int dmCount = dm.Size();
#endif
        outModes.Reserve(static_cast<size_t>(dmCount));
        for (int i = 0; i < dmCount; ++i)
        {
            PlayerDisplayModeEntry entry;
            entry.nativeModeIndex = i;
            entry.width = dm[i].Width;
            entry.height = dm[i].Height;
            entry.bpp = dm[i].Bpp;
            entry.refreshRate = dm[i].RefreshRate;
            outModes.PushBack(entry);
        }
        return true;
    }

    bool GetDesktopSize(int &width, int &height) const override
    {
        if (!m_Owner->m_SdlWindow) return false;
        const SDL_DisplayMode *desktop = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(m_Owner->m_SdlWindow));
        if (!desktop) return false;
        width = desktop->w;
        height = desktop->h;
        return true;
    }

    bool GetFullscreenSize(int &width, int &height) const override
    {
        return ReadBorderlessSize(m_Owner->m_SdlWindow, width, height);
    }

    void ApplyVerbose(bool enabled) override
    {
        CLogger::Get().SetLevel(enabled ? CLogger::LEVEL_DEBUG : CLogger::LEVEL_INFO);
    }
    void ApplyClipCursor(bool enabled) override
    {
        if (enabled) m_Owner->ClipCursor();
        else m_Owner->ReleaseCursorClip();
    }
    void ApplyWindowedStyle() override { m_Owner->SetWindowedWindowStyle(); }
    bool ApplyWindowPosition(int x, int y, bool center, int &actualX, int &actualY) override
    {
        SDL_Window *window = m_Owner->m_SdlWindow;
        if (center) x = y = SDL_WINDOWPOS_CENTERED;
        return SDL_SetWindowPosition(window, x, y) && SDL_SyncWindow(window) &&
               SDL_GetWindowPosition(window, &actualX, &actualY);
    }
    bool ApplyDisplayTransition(int driver, const PlayerDisplayModeEntry *mode, bool changeFullscreen,
                                bool fullscreen, XText &error) override
    {
        if (changeFullscreen && !fullscreen && IsRenderFullscreen())
        {
            m_Owner->OnStopFullscreen();
            if (IsRenderFullscreen())
            {
                error = "Cannot leave fullscreen before window resize";
                return false;
            }
        }
        if (mode && !m_Owner->OnChangeScreenMode(driver, mode->nativeModeIndex, mode))
        {
            error = "Cannot switch SDL display mode";
            return false;
        }
        if (changeFullscreen && fullscreen != IsRenderFullscreen())
        {
            if (fullscreen) m_Owner->OnGoFullscreen();
            else m_Owner->OnStopFullscreen();
            if (fullscreen != IsRenderFullscreen())
            {
                error = "Cannot switch SDL fullscreen state";
                return false;
            }
        }
        return true;
    }
    bool ScheduleRestart(bp_uint32_t) override { return false; }
private:
    CGamePlayer *m_Owner;
};

CGamePlayer::CGamePlayer()
    : m_State(eInitial),
      m_MainWindow(NULL),
      m_RenderWindow(NULL),
      m_SdlWindow(NULL),
      m_CKContext(NULL),
      m_RenderContext(NULL),
      m_RenderManager(NULL),
      m_MessageManager(NULL),
      m_TimeManager(NULL),
      m_AttributeManager(NULL),
      m_InputManager(NULL),
      m_MsgClick(-1),
      m_MsgDoubleClick(-1),
      m_GameInfo(NULL),
      m_AltEnterShortcutDown(false),
      m_AltF4ShortcutDown(false),
      m_HostRuntime(NULL) {}

CGamePlayer::~CGamePlayer()
{
    Shutdown();
    delete m_HostRuntime;
}

bool CGamePlayer::Init(const CGameConfig &config)
{
    return Init(config, config);
}

bool CGamePlayer::Init(const CGameConfig &runtimeConfig, const CGameConfig &persistentConfig, const bool *cli)
{
    if (m_State != eInitial)
        return true;

    // The application owns its persistent configuration identity and override.
    if (!VxSetUserConfigProfile("Ballance", "BALLANCE_USER_CONFIG_HOME"))
    {
        m_StartupError = "Failed to initialize the configuration directory.";
        return false;
    }

    m_PersistentConfig = persistentConfig;
    for (int i = 0; i < CGameConfig::eFieldCount; ++i)
        m_CliOverrides[i] = cli && cli[i];
    const bool automatic = runtimeConfig.rasterizer.Compare("auto") == 0;
    const char *choices[] = {PLAYER_RENDERER_CHOICES};
    int count = automatic ? int(sizeof(choices) / sizeof(*choices)) : 1;
    m_StartupError.Clear();
    bool numericGL = false;
    for (int attempt = 0; attempt < count; ++attempt)
    {
        m_Config = runtimeConfig;
        if (automatic)
            m_Config.rasterizer = choices[attempt];
        const XString choice = m_Config.rasterizer;
        SDL_ClearError();
        // Numeric selection needs driver enumeration before we know the
        // required window type. Re-enumerate the original index on retry.
        Startup result = StartGraphics(numericGL || choice == "opengl");
        if (result == Startup::Ready)
        {
            m_StartupError.Clear();
            return true;
        }
        const XString detail = SDL_GetError();
        Shutdown();
        if (result == Startup::NumericGL && !numericGL)
        {
            numericGL = true;
            --attempt;
            continue;
        }
        if (!m_StartupError.IsEmpty()) m_StartupError += "\n";
        m_StartupError += choice.IsEmpty() ? "Selected driver" : choice.CStr();
        m_StartupError += ": ";
        m_StartupError += detail.IsEmpty() ? "Initialization failed" : detail.CStr();
        const bool graphicsFailure = result == Startup::NoDriver || result == Startup::NoContext;
        if (!automatic || !graphicsFailure || attempt + 1 == count)
        {
            if (graphicsFailure && !automatic && choice == "sdlgpu")
                m_StartupError += "\nTry --rasterizer auto or --rasterizer opengl.";
            break;
        }
        const char *next = choices[attempt + 1];
        CLogger::Get().Warn("%s. Retrying with %s.", m_StartupError.CStr(),
                            SDL_strcmp(next, "opengl") == 0 ? "OpenGL" : "WebGPU");
    }
    CLogger::Get().Error("%s", m_StartupError.CStr());
    return false;
}

CGamePlayer::Startup CGamePlayer::StartGraphics(bool glWindow)
{
    if (!InitWindow(glWindow)) return Startup::Failed;
    if (!InitEngine(m_MainWindow))
    {
        SDL_SetError("Engine startup failed. See the player log for details.");
        return Startup::Failed;
    }
    Startup driver = InitDriver(glWindow);
    if (driver != Startup::Ready) return driver;

    CKRECT rc;
    VxGetClientRect(m_MainWindow, &rc);
    if (rc.right - rc.left != m_Config.width || rc.bottom - rc.top != m_Config.height)
    {
        ResizeWindow();
    }

    WIN_HANDLE handle = (!m_Config.childWindowRendering) ? m_MainWindow : m_RenderWindow;
    int renderWidth = m_Config.width;
    int renderHeight = m_Config.height;
    GetWindowPixelSize(m_SdlWindow, m_MainWindow, m_Config.width, m_Config.height, renderWidth, renderHeight);
    CKRECT rect = {0, 0, renderWidth, renderHeight};
    SDL_ClearError();
    m_RenderContext = m_RenderManager->CreateRenderContext(handle, m_Config.driver, &rect, FALSE, m_Config.bpp);
    if (!m_RenderContext)
    {
        if (!*SDL_GetError()) SDL_SetError("Graphics context creation failed (driver %d, %dx%d)",
                                          m_Config.driver, renderWidth, renderHeight);
        return Startup::NoContext;
    }

    CLogger::Get().Debug("Render Context created.");

    if (m_Config.fullscreen)
        OnGoFullscreen();

    if (m_SdlWindow)
    {
        SDL_ShowWindow(m_SdlWindow);
        SDL_RaiseWindow(m_SdlWindow);
    }

    m_HostService.CaptureStartupConfig(m_Config);
    m_State = eReady;
    return Startup::Ready;
}

bool CGamePlayer::Load(const char *filename)
{
    if (m_State == eInitial)
    {
        CLogger::Get().Error("Player is not initialized!");
        return false;
    }

    if (!filename || (*filename) == '\0')
    {
        filename = m_Config.GetPath(eCmoPath);
        if (!filename || (*filename) == '\0')
        {
            CLogger::Get().Error("No filename specified!");
            return false;
        }
    }

    if (!m_CKContext)
    {
        CLogger::Get().Error("CKContext is not initialized!");
        return false;
    }

    CKPathManager *pm = m_CKContext->GetPathManager();
    if (!pm)
    {
        CLogger::Get().Error("Failed to get CKPathManager!");
        return false;
    }

    XString resolvedFile = filename;
    CKERROR err = pm->ResolveFileName(resolvedFile, DATA_PATH_IDX);
    if (err != CK_OK)
    {
        CLogger::Get().Error("Failed to resolve filename %s", filename);
        return false;
    }

    RegisterCompositionPaths(pm, resolvedFile.CStr());
    if (!SetCompositionEnvironment(resolvedFile.CStr()))
        CLogger::Get().Warn("Failed to set composition environment path.");

    PlayerLifecycleResetForStartup(m_CKContext);
    m_CKContext->ClearAll();

    // Load the file and fills the array with loaded objects
    CKFile *f = m_CKContext->CreateCKFile();
    if (!f)
    {
        CLogger::Get().Error("Failed to create CKFile!");
        return false;
    }

    CKERROR res = f->OpenFile(resolvedFile.Str(), (CK_LOAD_FLAGS)(CK_LOAD_DEFAULT | CK_LOAD_CHECKDEPENDENCIES));
    if (res != CK_OK)
    {
        if (res == CKERR_PLUGINSMISSING)
        {
            ReportMissingGuids(f, resolvedFile.CStr());
        }
        m_CKContext->DeleteCKFile(f);

        CLogger::Get().Error("Failed to open file: %s", resolvedFile.CStr());
        return false;
    }

    CKObjectArray *array = CreateCKObjectArray();
    if (!array)
    {
        CLogger::Get().Error("Failed to create CKObjectArray!");
        m_CKContext->DeleteCKFile(f);
        return false;
    }

    res = f->LoadFileData(array);
    if (res != CK_OK)
    {
        CLogger::Get().Error("Failed to load file: %s", resolvedFile.CStr());
        m_CKContext->DeleteCKFile(f);
        DeleteCKObjectArray(array);
        return false;
    }

    m_CKContext->DeleteCKFile(f);
    DeleteCKObjectArray(array);

    return FinishLoad(filename, resolvedFile.CStr());
}

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
// Suspend the single Player stack until the next repaint. Update may itself
// suspend during a GPU readback, so never schedule a second concurrent tick.
EM_ASYNC_JS(void, WaitForBrowserFrame, (), {
    await new Promise(resolve => requestAnimationFrame(resolve));
});
#endif

void CGamePlayer::Run()
{
    while (Update())
    {
#ifdef __EMSCRIPTEN__
#if defined(BALLANCE_WEB_TESTS)
        extern void ReportWebFrame(CGamePlayer &);
        ReportWebFrame(*this);
#endif
        WaitForBrowserFrame();
#endif
    }
    PlayerLifecycleExit();
}

bool CGamePlayer::Update()
{
    DrainPlayerCommands();

    // Watches have already copied the input they need. Player owns draining
    // every event, including text payloads, once per iteration.
    SDL_Event windowEvent;
    while (SDL_PollEvent(&windowEvent))
    {
        if (windowEvent.type == SDL_EVENT_QUIT) return false;
        if (windowEvent.type < SDL_EVENT_WINDOW_FIRST || windowEvent.type > SDL_EVENT_WINDOW_LAST)
            continue;
        if (!m_SdlWindow || windowEvent.window.windowID != SDL_GetWindowID(m_SdlWindow))
            continue;

        switch (windowEvent.type)
        {
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            return false;
        case SDL_EVENT_WINDOW_RESIZED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
            OnSize();
            break;
        case SDL_EVENT_WINDOW_MOVED:
            OnMove();
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            OnActivateApp(true);
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            OnActivateApp(false);
            break;
        default:
            break;
        }
    }

#ifdef __EMSCRIPTEN__
    // SDL mouse events use canvas window units. Picking uses drawable pixels,
    // which can change independently on zoom, fullscreen and high-DPI displays.
    if (m_InputManager && m_SdlWindow && m_RenderContext)
    {
        int width = 0, height = 0;
        if (SDL_GetWindowSize(m_SdlWindow, &width, &height) && width > 0 && height > 0)
            m_InputManager->SetInputViewport(m_MainWindow, VxRect(0, 0, float(width), float(height)),
                                             m_RenderContext->GetWidth(), m_RenderContext->GetHeight());
    }
#endif
    player_sdl_shortcuts::KeyboardShortcutState shortcutState = {
        m_AltEnterShortcutDown,
        m_AltF4ShortcutDown,
    };
    switch (player_sdl_shortcuts::UpdateKeyboardShortcuts(SDL_GetKeyboardState(NULL),
                                                          SDL_GetModState(),
                                                          shortcutState))
    {
    case player_sdl_shortcuts::KeyboardShortcutToggleFullscreen:
        OnSwitchFullscreen();
        break;
    case player_sdl_shortcuts::KeyboardShortcutQuit:
        return false;
    case player_sdl_shortcuts::KeyboardShortcutNone:
        break;
    }
    m_AltEnterShortcutDown = shortcutState.altEnterDown;
    m_AltF4ShortcutDown = shortcutState.altF4Down;

    m_HostService.DrainPendingActions();
    if (!PlayerLifecycleReady(m_TimeManager)) {
        m_TimeManager->ResetChronos(TRUE, TRUE);
        SDL_Delay(1);
        return true;
    }
    float beforeRender = 0.0f;
    float beforeProcess = 0.0f;
    m_TimeManager->GetTimeToWaitForLimits(beforeRender, beforeProcess);
    if (beforeProcess <= 0)
    {
        m_TimeManager->ResetChronos(FALSE, TRUE);
        Process();
    }
    if (beforeRender <= 0)
    {
        m_TimeManager->ResetChronos(TRUE, FALSE);
        Render();
    }

    return true;
}

void CGamePlayer::Process()
{
    m_CKContext->Process();
}

void CGamePlayer::Render()
{
    m_RenderContext->Render();
}

void CGamePlayer::Shutdown()
{
    if (m_State != eInitial && !m_PersistentConfig.SaveToIni())
        CLogger::Get().Error("Failed to save config: %s", m_PersistentConfig.GetPath(eConfigPath));

    if (m_GameInfo)
    {
        delete m_GameInfo;
        m_GameInfo = NULL;
    }

    ShutdownEngine();
    ShutdownWindow();

    if (m_State != eInitial)
    {
        m_State = eInitial;
        CLogger::Get().Debug("Player shut down.");
    }
}

void CGamePlayer::Play()
{
    m_State = ePlaying;
    m_CKContext->Play();
    CLogger::Get().Debug("Game is playing.");
}

void CGamePlayer::Pause()
{
    m_State = ePaused;
    m_CKContext->Pause();
    CLogger::Get().Debug("Game is paused.");
}

void CGamePlayer::Reset()
{
    m_State = ePlaying;
    PlayerLifecycleResetForStartup(m_CKContext);
    m_CKContext->Play();
    CLogger::Get().Debug("Game is reset.");
}

static CKERROR LogRedirect(CKUICallbackStruct &cbStruct, void *userData)
{
    if (cbStruct.Reason == CKUIM_OUTTOCONSOLE ||
        cbStruct.Reason == CKUIM_OUTTOINFOBAR ||
        cbStruct.Reason == CKUIM_DEBUGMESSAGESEND)
    {
        static XString text = "";
        if (text.Compare(cbStruct.ConsoleString))
        {
            CLogger::Get().Info(cbStruct.ConsoleString);
            text = cbStruct.ConsoleString;
        }
    }
    return CK_OK;
}

bool CGamePlayer::InitWindow(bool glWindow)
{
    ConfigureSdlVideoDriver();

    if (!SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_EVENTS))
    {
        CLogger::Get().Error("Failed to initialize SDL video backend: %s", SDL_GetError());
        return false;
    }

    m_VideoInitialized = true;
    m_Config.childWindowRendering = false;

    SDL_WindowFlags flags = SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (glWindow)
    {
        flags |= SDL_WINDOW_OPENGL;
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#ifdef __APPLE__
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#else
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
#endif
    }
    if (m_Config.borderless)
        flags = (SDL_WindowFlags)(flags | SDL_WINDOW_BORDERLESS);
    if (m_Config.fullscreen)
        flags = (SDL_WindowFlags)(flags | SDL_WINDOW_FULLSCREEN);

    m_SdlWindow = SDL_CreateWindow("Ballance", m_Config.width, m_Config.height, flags);
    if (!m_SdlWindow)
    {
        CLogger::Get().Error("Failed to create SDL window: %s", SDL_GetError());
        return false;
    }

    int x = m_Config.posX;
    int y = m_Config.posY;
    if (x == 2147483647 || y == 2147483647)
    {
        SDL_SetWindowPosition(m_SdlWindow, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        SDL_GetWindowPosition(m_SdlWindow, &x, &y);
    }
    else
    {
        SDL_SetWindowPosition(m_SdlWindow, x, y);
    }

    m_MainWindow = (WIN_HANDLE)m_SdlWindow;
    m_RenderWindow = NULL;

    m_Config.posX = x;
    m_Config.posY = y;

    return true;
}

void CGamePlayer::ShutdownWindow()
{
    if (!m_VideoInitialized) return;
    if (m_SdlWindow && m_Config.fullscreen)
        RestoreDisplayMode();

    if (m_SdlWindow)
    {
        SDL_DestroyWindow(m_SdlWindow);
        m_SdlWindow = NULL;
    }
    m_MainWindow = NULL;
    m_RenderWindow = NULL;

    SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_EVENTS);
    m_VideoInitialized = false;
}

bool CGamePlayer::InitEngine(WIN_HANDLE mainWindow)
{
    if (!PlayerLifecycleCanStart())
    {
        CLogger::Get().Error("Previous engine cleanup incomplete. Restart Player.");
        return false;
    }
    try
    {
        XFixedArray<XText, BP_PATH_EXECUTABLE + 1> resolved;
        XString exe;
        if (!GetExecutableDirectory(exe))
            return false;
        resolved[BP_PATH_EXECUTABLE] = PlayerHostSession::ExecutablePath();
        for (int i = 0; i <= eDataPath; ++i)
        {
            XString path;
            if (ResolveRuntimePath(m_Config, static_cast<PathCategory>(i), path))
                resolved[i] = path.CStr();
        }
        XBuffer<XText> paths{exe.CStr()};
        for (int kind : {BP_PATH_RENDER_ENGINES, BP_PATH_MANAGERS, BP_PATH_BUILDING_BLOCKS, BP_PATH_PLUGINS})
        {
            if (resolved[kind].IsEmpty()) return false;
            paths.PushBack(resolved[kind]);
        }
        const XText &root = resolved[BP_PATH_ROOT];
        if (userlayout::UsesUserData(m_Config.GetRuntimeBasePath()))
            for (const char *folder : {"Managers", "BuildingBlocks", "Plugins", "RenderEngines"})
                paths.PushBack(root + "/" + folder);
        PlayerHostSession &session = PlayerHostSession::Active();
        session.installation.Acquire(root.CStr(), paths, true);
        if (!session.installation)
            throw std::runtime_error("installation in use by updater");
        session.paths = resolved;
    }
    catch (const std::exception &e)
    {
        CLogger::Get().Error("Installation interlock: %s", e.what());
        return false;
    }
    if (CKStartUp() != CK_OK)
    {
        PlayerHostSession::Active().Clear();
        CLogger::Get().Error("CK Engine can not start up!");
        return false;
    }

    CLogger::Get().Debug("CK Engine starts up successfully.");

    CKPluginManager *pluginManager = CKGetPluginManager();
    if (!InitPlugins(pluginManager))
    {
        CLogger::Get().Error("Failed to initialize plugins.");
        CKShutdown();
        PlayerHostSession::Active().Clear();
        return false;
    }

    int renderEngine = FindRenderEngine(pluginManager);
    if (renderEngine == -1)
    {
        CLogger::Get().Error("Failed to initialize render engine.");
        CKShutdown();
        PlayerHostSession::Active().Clear();
        return false;
    }

    CLogger::Get().Debug("Render Engine initialized.");
    if (!m_HostRuntime)
        m_HostRuntime = new HostRuntimeAdapter(this);
    m_HostService.Attach(m_HostRuntime, m_CliOverrides, CGameConfig::eFieldCount);
    m_HostService.RegisterActive();
#if CKVERSION == 0x13022002
    CKERROR res = CKCreateContext(&m_CKContext, mainWindow, renderEngine, 0);
#else
    CKERROR res = CKCreateContext(&m_CKContext, mainWindow, 0);
#endif
    if (res != CK_OK)
    {
        CLogger::Get().Error("Failed to initialize CK Engine.");
        if (m_CKContext)
            ShutdownEngine();
        else
        {
            m_HostService.BeginShutdown();
            CKShutdown();
            m_HostService.UnregisterActive();
            PlayerLifecycleReleaseInstallation(PlayerHostSession::Active().installation);
            PlayerHostSession::Active().Clear();
        }
        return false;
    }

    CLogger::Get().Debug("CK Engine initialized.");

    m_CKContext->SetVirtoolsVersion(CK_VIRTOOLS_DEV, 0x2000043);
    m_CKContext->SetInterfaceMode(FALSE, LogRedirect, 0);

    if (!SetupManagers())
    {
        CLogger::Get().Error("Failed to setup managers.");
        ShutdownEngine();
        return false;
    }

    if (!SetupPaths())
    {
        CLogger::Get().Error("Failed to setup paths.");
        ShutdownEngine();
        return false;
    }

    return true;
}

void CGamePlayer::ShutdownEngine()
{
    m_HostService.BeginShutdown();
    if (m_CKContext)
    {
        m_CKContext->Reset();
        m_CKContext->ClearAll();

        if (m_RenderManager && m_RenderContext)
        {
            m_RenderManager->DestroyRenderContext(m_RenderContext);
            m_RenderContext = NULL;
        }

        CKCloseContext(m_CKContext);
        m_CKContext = NULL;

        m_RenderManager = NULL;
        m_MessageManager = NULL;
        m_TimeManager = NULL;
        m_AttributeManager = NULL;
        m_InputManager = NULL;

        CKShutdown();
        m_HostService.UnregisterActive();
        PlayerLifecycleReleaseInstallation(PlayerHostSession::Active().installation);
        PlayerHostSession::Active().Clear();
    }
}

CGamePlayer::Startup CGamePlayer::InitDriver(bool glWindow)
{
    int driverCount = m_RenderManager->GetRenderDriverCount();
    if (driverCount == 0)
    {
        SDL_SetError("No render driver found");
        return Startup::NoDriver;
    }

    if (driverCount == 1)
    {
        CLogger::Get().Debug("Found a render driver");
    }
    else
    {
        CLogger::Get().Debug("Found %d render drivers", driverCount);
    }

    DriverMap &drivers = m_HostService.Drivers();
    drivers = DriverMap{};
    for (int i = 0; i < driverCount; ++i)
    {
        const VxDriverDesc *candidate = m_RenderManager->GetRenderDriverDescription(i);
        if (candidate)
            drivers.Add(i, candidate->DriverName, candidate->Caps2D.Family == CKRST_OPENGL);
    }
    const int selected = drivers.Resolve(m_Config, -1);
    if (selected < 0)
    {
        SDL_SetError("Requested render driver is unavailable");
        return Startup::NoDriver;
    }
    if (m_Config.rasterizer.IsEmpty())
    {
        const VxDriverDesc *candidate = m_RenderManager->GetRenderDriverDescription(selected);
        const bool gl = candidate && candidate->Caps2D.Family == CKRST_OPENGL;
        if (gl && !glWindow) return Startup::NumericGL;
        if (!gl && glWindow)
        {
            SDL_SetError("The selected OpenGL driver changed during startup");
            return Startup::NoDriver;
        }
    }
    m_Config.driver = selected;
    CLogger::Get().Info("Selected render driver %d", selected);

    if (m_Config.manualSetup)
    {
        if (OpenSetupDialog())
            m_HostService.CommitWindowMode();
        m_Config.manualSetup = false;
        m_PersistentConfig.manualSetup = false;
    }

    VxDriverDesc *drDesc = m_RenderManager->GetRenderDriverDescription(m_Config.driver);
    if (!drDesc)
    {
        SDL_SetError("Selected render driver %d is no longer available", m_Config.driver);
        return Startup::NoDriver;
    }

    CLogger::Get().Debug("Render Driver ID: %d", m_Config.driver);
    CLogger::Get().Debug("Render Driver Name: %s", drDesc->DriverName);
    CLogger::Get().Debug("Render Driver Desc: %s", drDesc->DriverDesc);

    PlayerDisplayModeEntry selectedMode{};
    if (!m_HostRuntime->ResolveMode(m_Config, m_Config.driver, selectedMode))
    {
        CLogger::Get().Error("Unable to find screen mode: %d x %d x %d", m_Config.width, m_Config.height, m_Config.bpp);
        if (OpenSetupDialog())
        {
            m_HostService.CommitWindowMode();
        }
        else
        {
            SetDefaultValuesForDriver();
        }

        if (!m_HostRuntime->ResolveMode(m_Config, m_Config.driver, selectedMode))
        {
            CLogger::Get().Error("Unable to find screen mode: %d x %d x %d", m_Config.width, m_Config.height, m_Config.bpp);
            return Startup::Failed;
        }
    }

    m_Config.screenMode = selectedMode.nativeModeIndex;
    m_Config.bpp = selectedMode.bpp;
    CLogger::Get().Debug("Screen Mode: %d x %d x %d", m_Config.width, m_Config.height, m_Config.bpp);

    return Startup::Ready;
}

bool CGamePlayer::FinishLoad(const char *filename, const char *resolvedFile)
{
    if (!filename)
        return false;

    InterfaceManager *im = (InterfaceManager *)m_CKContext->GetManagerByGuid(TT_INTERFACE_MANAGER_GUID);
    if (im)
    {
        im->SetDriver(m_Config.driver);
        im->SetScreenMode(m_Config.screenMode);
        im->SetRookie(m_Config.rookie);
        im->SetTaskSwitchEnabled(true);

        if (m_GameInfo)
        {
            delete m_GameInfo;
            m_GameInfo = NULL;
        }

        m_GameInfo = new CGameInfo(im->GetDefaultRegistryPath());
        strcpy(m_GameInfo->path, ".");
        strcpy(m_GameInfo->fileName, filename);
        im->SetGameInfo(m_GameInfo);
    }

    // Retrieve the level
    CKLevel *level = m_CKContext->GetCurrentLevel();
    if (!level)
    {
        CLogger::Get().Error("Failed to retrieve the level!");
        return false;
    }

    // Add the render context to the level
    level->AddRenderContext(m_RenderContext, TRUE);

    // Take the first camera we found and attach the viewpoint to it.
    // (in case it is not set by the composition later)
    const XObjectPointerArray cams = m_CKContext->GetObjectListByType(CKCID_CAMERA, TRUE);
    if (cams.Size() != 0)
        m_RenderContext->AttachViewpointToCamera((CKCamera *)cams[0]);

    // Hide curves ?
    int curveCount = m_CKContext->GetObjectsCountByClassID(CKCID_CURVE);
    CK_ID *curve_ids = m_CKContext->GetObjectsListByClassID(CKCID_CURVE);
    for (int i = 0; i < curveCount; ++i)
    {
        CKMesh *mesh = ((CKCurve *)m_CKContext->GetObject(curve_ids[i]))->GetCurrentMesh();
        if (mesh)
            mesh->Show(CKHIDE);
    }

    m_MenuScale = 0;
    if (m_Config.applyHotfix && m_CKContext->GetManagerByGuid(TT_INTERFACE_MANAGER_GUID) != NULL)
    {
        if (!EditScript(level, m_Config, resolvedFile))
        {
            CLogger::Get().Warn("Failed to apply hotfixes on script!");
        }

        if (m_RenderContext->GetCurrentRenderOptions() & CK_RENDER_FIT2DTOCAMERA)
            m_MenuScale = GetMenuScale(m_RenderContext);
        CLogger::Get().Debug("Hotfixes applied on script.");
    }

    // Launch the default scene
    level->LaunchScene(NULL);

    // ReRegister OnClick Message in case it changed
    m_MsgClick = m_MessageManager->AddMessageType("OnClick");
    m_MsgDoubleClick = m_MessageManager->AddMessageType("OnDblClick");

    // Render the first frame
    m_RenderContext->Render();

    return true;
}

void CGamePlayer::ReportMissingGuids(CKFile *file, const char *resolvedFile)
{
    // retrieve the list of missing plugins/guids
    const XClassArray<CKFilePluginDependencies> *p = file->GetMissingPlugins();
    for (CKFilePluginDependencies *it = p->Begin(); it != p->End(); it++)
    {
        const int count = it->m_Guids.Size();
        for (int i = 0; i < count; i++)
        {
            if (!it->ValidGuids[i])
            {
                if (resolvedFile)
                    CLogger::Get().Error("File Name : %s\nMissing GUIDS:\n", resolvedFile);
                CLogger::Get().Error("%x,%x\n", it->m_Guids[i].d1, it->m_Guids[i].d2);
            }
        }
    }
}

bool CGamePlayer::InitPlugins(CKPluginManager *pluginManager)
{
    if (!pluginManager)
        return false;

#ifdef BALLANCE_STATIC_MODULES
    if (!RegisterStaticPlugins(pluginManager))
    {
        CLogger::Get().Error("Failed to register static plugins.");
        return false;
    }

    CLogger::Get().Debug("Static plugins registered.");
    return true;
#else
    if (!LoadRenderEngines(pluginManager))
    {
        CLogger::Get().Error("Failed to load render engine!");
        return false;
    }

    if (!LoadManagers(pluginManager))
    {
        CLogger::Get().Error("Failed to load managers!");
        return false;
    }

    if (!LoadBuildingBlocks(pluginManager))
    {
        CLogger::Get().Error("Failed to load building blocks!");
        return false;
    }

    if (!LoadPlugins(pluginManager))
    {
        CLogger::Get().Error("Failed to load plugins!");
        return false;
    }

    return true;
#endif
}

bool CGamePlayer::LoadRenderEngines(CKPluginManager *pluginManager)
{
    if (!pluginManager)
        return false;

    XString path;
    if ((!ResolveRuntimePath(m_Config, eRenderEnginePath, path, true) ||
         !utils::DirectoryExists(path.CStr()) ||
         pluginManager->ParsePlugins(ToCKString(path.CStr())) == 0) &&
        !ParsePluginsFromExecutableDirectory(pluginManager))
    {
        CLogger::Get().Error("Render engine parse error.");
        return false;
    }

    CLogger::Get().Debug("Render engine loaded.");

    return true;
}

bool CGamePlayer::LoadManagers(CKPluginManager *pluginManager)
{
    if (!pluginManager)
        return false;

    XString path;
    if (!ResolveRuntimePath(m_Config, eManagerPath, path, true) || !utils::DirectoryExists(path.CStr()))
    {
        if (!ParsePluginsFromExecutableDirectory(pluginManager))
        {
            CLogger::Get().Error("Managers directory does not exist!");
            return false;
        }
        CLogger::Get().Debug("Managers loaded.");
        return true;
    }

    CLogger::Get().Debug("Loading managers from %s", path.CStr());

    if (pluginManager->ParsePlugins(ToCKString(path.CStr())) == 0)
    {
        CLogger::Get().Error("Managers parse error.");
        return false;
    }
    ParseGameFolderModules(m_Config, pluginManager, "Managers");

    CLogger::Get().Debug("Managers loaded.");

    return true;
}

bool CGamePlayer::LoadBuildingBlocks(CKPluginManager *pluginManager)
{
    if (!pluginManager)
        return false;

    XString path;
    if (!ResolveRuntimePath(m_Config, eBuildingBlockPath, path, true) || !utils::DirectoryExists(path.CStr()))
    {
        if (!ParsePluginsFromExecutableDirectory(pluginManager))
        {
            CLogger::Get().Error("BuildingBlocks directory does not exist!");
            return false;
        }
        CLogger::Get().Debug("Building blocks loaded.");
        return true;
    }

    CLogger::Get().Debug("Loading building blocks from %s", path.CStr());

    if (pluginManager->ParsePlugins(ToCKString(path.CStr())) == 0)
    {
        CLogger::Get().Error("Behaviors parse error.");
        return false;
    }
    ParseGameFolderModules(m_Config, pluginManager, "BuildingBlocks");

    CLogger::Get().Debug("Building blocks loaded.");

    return true;
}

bool CGamePlayer::LoadPlugins(CKPluginManager *pluginManager)
{
    if (!pluginManager)
        return false;

    XString path;
    if (!ResolveRuntimePath(m_Config, ePluginPath, path, true) || !utils::DirectoryExists(path.CStr()))
    {
        if (!ParsePluginsFromExecutableDirectory(pluginManager))
        {
            CLogger::Get().Error("Plugins directory does not exist!");
            return false;
        }
        CLogger::Get().Debug("Plugins loaded.");
        return true;
    }

    CLogger::Get().Debug("Loading plugins from %s", path.CStr());

    if (pluginManager->ParsePlugins(ToCKString(path.CStr())) == 0)
    {
        CLogger::Get().Error("Plugins parse error.");
        return false;
    }

    CLogger::Get().Debug("Plugins loaded.");

    return true;
}

bool CGamePlayer::UnloadPlugins(CKPluginManager *pluginManager, CK_PLUGIN_TYPE type, CKGUID guid)
{
    if (!pluginManager)
        return false;

    const int count = pluginManager->GetPluginCount(type);
    for (int i = 0; i < count; ++i)
    {
        CKPluginEntry *entry = pluginManager->GetPluginInfo(type, i);
        CKPluginInfo &info = entry->m_PluginInfo;
        if (info.m_GUID == guid)
        {
            if (pluginManager->UnLoadPluginDll(entry->m_PluginDllIndex) == CK_OK)
                return true;
            break;
        }
    }

    return false;
}

int CGamePlayer::FindRenderEngine(CKPluginManager *pluginManager)
{
    if (!pluginManager)
        return -1;

    int count = pluginManager->GetPluginCount(CKPLUGIN_RENDERENGINE_DLL);
    for (int i = 0; i < count; ++i)
    {
        CKPluginEntry *entry = pluginManager->GetPluginInfo(CKPLUGIN_RENDERENGINE_DLL, i);
        if (!entry)
            break;

        CKPluginDll *dll = pluginManager->GetPluginDllInfo(entry->m_PluginDllIndex);
        if (!dll)
            break;

        if (IsDefaultRenderEngineDll(dll->m_DllFileName.Str()))
            return i;
    }

    return -1;
}

bool CGamePlayer::SetupManagers()
{
    m_RenderManager = m_CKContext->GetRenderManager();
    if (!m_RenderManager)
    {
        CLogger::Get().Error("Unable to get Render Manager.");
        return false;
    }

    m_MessageManager = m_CKContext->GetMessageManager();
    if (!m_MessageManager)
    {
        CLogger::Get().Error("Unable to get Message Manager.");
        return false;
    }

    m_TimeManager = m_CKContext->GetTimeManager();
    if (!m_TimeManager)
    {
        CLogger::Get().Error("Unable to get Time Manager.");
        return false;
    }

    m_AttributeManager = m_CKContext->GetAttributeManager();
    if (!m_AttributeManager)
    {
        CLogger::Get().Error("Unable to get Attribute Manager.");
        return false;
    }

    m_InputManager = (CKInputManager *)m_CKContext->GetManagerByGuid(INPUT_MANAGER_GUID);
    if (!m_InputManager)
    {
        CLogger::Get().Error("Unable to get Input Manager.");
        return false;
    }

    InterfaceManager *interfaceManager = InterfaceManager::GetManager(m_CKContext);
    if (interfaceManager)
    {
        interfaceManager->SetDefaultRegistryPath("\"Software\\\\Ballance\\\\Settings\"");
        interfaceManager->SetPlayerCommandHandler(&CGamePlayer::HandlePlayerCommand, this);
    }

    return true;
}

void CGamePlayer::DrainPlayerCommands()
{
    if (!m_CKContext)
        return;

    InterfaceManager *interfaceManager = InterfaceManager::GetManager(m_CKContext);
    if (!interfaceManager)
        return;

    TTPlayerCommand command;
    while (interfaceManager->PollPlayerCommand(command))
        ExecutePlayerCommand(interfaceManager, command);
}

int CGamePlayer::ExecutePlayerCommand(InterfaceManager *manager, const TTPlayerCommand &command)
{
    (void)manager;

    switch (command.type)
    {
    case TT_PLAYER_COMMAND_NO_GAMEINFO:
        OnExceptionCMO();
        return 1;

    case TT_PLAYER_COMMAND_CMO_RESTART:
        OnReturn();
        return 1;

    case TT_PLAYER_COMMAND_CMO_LOAD:
        return OnLoadCMO(command.text.CStr()) ? 1 : 0;

    case TT_PLAYER_COMMAND_EXIT_TO_SYSTEM:
        OnExitToSystem();
        return 1;

    case TT_PLAYER_COMMAND_EXIT_TO_TITLE:
        OnExitToTitle();
        return 1;

    case TT_PLAYER_COMMAND_LIMIT_FPS:
        if (m_TimeManager && command.param0 > 0)
        {
            m_TimeManager->SetFrameRateLimit((float)command.param0);
            m_TimeManager->ChangeLimitOptions(CK_FRAMERATE_LIMIT);
        }
        return 1;

    case TT_PLAYER_COMMAND_SCREEN_MODE_CHANGE:
        return OnChangeScreenMode(command.param1, command.param0);

    case TT_PLAYER_COMMAND_GO_FULLSCREEN:
        return m_HostService.SetUserFullscreen(true) ? 1 : 0;

    case TT_PLAYER_COMMAND_STOP_FULLSCREEN:
        return m_HostService.SetUserFullscreen(false) ? 1 : 0;

    default:
        CLogger::Get().Warn("Unknown player command: %d", command.type);
        return 0;
    }
}

int CGamePlayer::HandlePlayerCommand(InterfaceManager *manager, const TTPlayerCommand &command, void *userData)
{
    CGamePlayer *player = (CGamePlayer *)userData;
    if (!player)
        return 0;
    return player->ExecutePlayerCommand(manager, command);
}

bool CGamePlayer::SetupPaths()
{
    CKPathManager *pm = m_CKContext->GetPathManager();
    if (!pm)
    {
        CLogger::Get().Error("Unable to get Path Manager.");
        return false;
    }

    XString path;
    if (!ResolveRuntimePath(m_Config, eDataPath, path, true))
    {
        CLogger::Get().Error("Failed to resolve data path.");
        return false;
    }
    if (!utils::DirectoryExists(path.CStr()))
    {
        CLogger::Get().Error("Data path is not found.");
        return false;
    }
    XString dataPath = path.CStr();
    pm->AddPath(DATA_PATH_IDX, dataPath);
    CLogger::Get().Debug("Data path: %s", dataPath.CStr());

    if (!ResolveRuntimePath(m_Config, eSoundPath, path, true))
    {
        CLogger::Get().Error("Failed to resolve sounds path.");
        return false;
    }
    if (!utils::DirectoryExists(path.CStr()))
    {
        CLogger::Get().Error("Sounds path is not found.");
        return false;
    }
    XString soundPath = path.CStr();
    pm->AddPath(SOUND_PATH_IDX, soundPath);
    CLogger::Get().Debug("Sounds path: %s", soundPath.CStr());

    if (!ResolveRuntimePath(m_Config, eBitmapPath, path, true))
    {
        CLogger::Get().Error("Failed to resolve bitmap path.");
        return false;
    }
    if (!utils::DirectoryExists(path.CStr()))
    {
        CLogger::Get().Error("Bitmap path is not found.");
        return false;
    }
    XString bitmapPath = path.CStr();
    pm->AddPath(BITMAP_PATH_IDX, bitmapPath);
    CLogger::Get().Debug("Bitmap path: %s", bitmapPath.CStr());

    return true;
}

void CGamePlayer::ResizeWindow()
{
    if (m_SdlWindow)
        SDL_SetWindowSize(m_SdlWindow, m_Config.width, m_Config.height);
    return;
}

bool CGamePlayer::GetDisplayMode(int &width, int &height, int &bpp, int driver, int screenMode)
{
    VxDriverDesc *drDesc = m_RenderManager->GetRenderDriverDescription(driver);
    if (!drDesc)
        return false;

#if CKVERSION == 0x13022002
    if (screenMode < 0 || screenMode >= drDesc->DisplayModeCount)
        return false;
#else
    if (screenMode < 0 || screenMode >= drDesc->DisplayModes.Size())
        return false;
#endif

    const VxDisplayMode &dm = drDesc->DisplayModes[screenMode];
    width = dm.Width;
    height = dm.Height;
    bpp = dm.Bpp;

    return true;
}

void CGamePlayer::SetDefaultValuesForDriver()
{
    m_Config.width = PLAYER_DEFAULT_WIDTH;
    m_Config.height = PLAYER_DEFAULT_HEIGHT;
    m_Config.bpp = PLAYER_DEFAULT_BPP;
    m_HostService.CommitWindowMode();
}

void CGamePlayer::SyncPersistentWindowPosition()
{
    m_HostService.NotifyConfigChanged();
    m_PersistentConfig.posX = m_Config.posX;
    m_PersistentConfig.posY = m_Config.posY;
}

bool CGamePlayer::IsRenderFullscreen() const
{
    if (!m_RenderContext)
        return false;
    return m_RenderContext->IsFullScreen() == TRUE;
}

bool CGamePlayer::GoFullscreen()
{
    if (!m_RenderContext)
        return false;

    if (IsRenderFullscreen())
        return true;

    int width = m_Config.width;
    int height = m_Config.height;
    GetWindowPixelSize(m_SdlWindow, m_MainWindow, m_Config.width, m_Config.height, width, height);

    m_Config.fullscreen = true;
    if (m_RenderContext->GoFullScreen(width, height, m_Config.bpp, m_Config.driver) != CK_OK)
    {
        CLogger::Get().Debug("GoFullScreen Failed");
        m_Config.fullscreen = false;
        return false;
    }

    return true;
}

bool CGamePlayer::StopFullscreen()
{
    if (!m_RenderContext)
        return false;

    if (!IsRenderFullscreen())
    {
        m_Config.fullscreen = false;
        return true;
    }

    if (m_RenderContext->StopFullScreen() != CK_OK)
    {
        CLogger::Get().Debug("StopFullscreen Failed");
        return false;
    }

    m_Config.fullscreen = false;
    return true;
}

void CGamePlayer::RestoreDisplayMode()
{
    if (!ApplyBorderlessFullscreen(m_SdlWindow, false))
        CLogger::Get().Warn("Failed to leave fullscreen: %s", SDL_GetError());
}

void CGamePlayer::SetWindowedWindowStyle()
{
    if (m_SdlWindow)
    {
        SDL_SetWindowFullscreen(m_SdlWindow, false);
        SDL_SetWindowBordered(m_SdlWindow, !m_Config.borderless);
        SDL_SetWindowSize(m_SdlWindow, m_Config.width, m_Config.height);
        SDL_SetWindowPosition(m_SdlWindow, m_Config.posX, m_Config.posY);
        SDL_SyncWindow(m_SdlWindow);
    }
    return;
}

bool CGamePlayer::ClipCursor()
{
    if (m_SdlWindow)
        SDL_SetWindowMouseGrab(m_SdlWindow, m_Config.clipCursor ? true : false);
    return true;
}

bool CGamePlayer::ReleaseCursorClip()
{
    if (m_SdlWindow)
        SDL_SetWindowMouseGrab(m_SdlWindow, false);
    return true;
}

bool CGamePlayer::OpenSetupDialog()
{
    return false;
}

void CGamePlayer::OnDestroy()
{
}

void CGamePlayer::OnMove()
{
    if (!m_Config.fullscreen)
    {
        int x, y;
        if (!m_SdlWindow || !SDL_GetWindowPosition(m_SdlWindow, &x, &y) ||
            (x == m_Config.posX && y == m_Config.posY))
            return;
        m_Config.posX = x;
        m_Config.posY = y;
        if (m_State != eInitial)
            SyncPersistentWindowPosition();
    }
}

void CGamePlayer::OnSize()
{
    if (m_MainWindow)
    {
        CKRECT rc;
        if (VxGetClientRect(m_MainWindow, &rc))
        {
            int width = rc.right - rc.left;
            int height = rc.bottom - rc.top;
            int windowWidth = width, windowHeight = height;
            if (m_SdlWindow)
            {
                SDL_GetWindowSize(m_SdlWindow, &windowWidth, &windowHeight);
                SDL_GetWindowSizeInPixels(m_SdlWindow, &width, &height);
            }
            if (width > 0 && height > 0)
            {
                if (IsRenderFullscreen())
                    m_HostService.WindowResized(windowWidth, windowHeight);
                else if (!m_Config.fullscreen)
                {
                    m_HostService.WindowResized(windowWidth, windowHeight);
                    if (m_RenderContext && (m_RenderContext->GetWidth() != width || m_RenderContext->GetHeight() != height))
                    {
                        CKERROR res = m_RenderContext->Resize(0, 0, width, height, VX_RESIZE_NOMOVE);
                        if (res != CK_OK)
                            CLogger::Get().Warn("Failed to resize render context: %d", res);
                        else
                            CLogger::Get().Debug("Render context resized to %dx%d pixels (window %dx%d)",
                                                 width, height, windowWidth, windowHeight);
                    }
                }
            }
        }
    }

    if (m_MenuScale > 0 && m_RenderContext)
    {
        const float scale = GetMenuScale(m_RenderContext);
        ResizeMenu(m_RenderContext, m_MenuScale, scale);
        m_MenuScale = scale;
    }
    ClipCursor();
}

void CGamePlayer::OnPaint()
{
    if (m_RenderContext && !m_Config.fullscreen)
        Render();
}

void CGamePlayer::OnClose()
{
    SDL_Event quitEvent;
    SDL_zero(quitEvent);
    quitEvent.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&quitEvent);
}

void CGamePlayer::OnActivateApp(bool active)
{
    static bool wasFullscreen = false;
    static bool firstDeActivate = true;

    if (m_State == eInitial)
        return;

    if (!active)
    {
        if (m_CKContext)
        {
            if (!m_Config.alwaysHandleInput)
                m_InputManager->Pause(TRUE);

            ReleaseCursorClip();

            if (IsRenderFullscreen())
            {
                if (firstDeActivate)
                    wasFullscreen = true;
                OnStopFullscreen();
            }
            else if (firstDeActivate)
            {
                wasFullscreen = false;
            }
        }
        firstDeActivate = false;
        m_State = eFocusLost;
    }
    else
    {
        if (wasFullscreen && !firstDeActivate)
            OnGoFullscreen();

        ClipCursor();

        if (!m_Config.alwaysHandleInput)
            m_InputManager->Pause(FALSE);

        firstDeActivate = true;
        m_State = ePlaying;
    }
}


void CGamePlayer::OnClick(bool dblClk)
{
    if (!m_RenderManager)
        return;

    float mouseX = 0.0f;
    float mouseY = 0.0f;
    SDL_GetMouseState(&mouseX, &mouseY);
    if (m_SdlWindow && m_RenderContext)
    {
        int windowWidth = 0;
        int windowHeight = 0;
        if (SDL_GetWindowSize(m_SdlWindow, &windowWidth, &windowHeight) &&
            windowWidth > 0 && windowHeight > 0)
        {
            mouseX *= static_cast<float>(m_RenderContext->GetWidth()) / static_cast<float>(windowWidth);
            mouseY *= static_cast<float>(m_RenderContext->GetHeight()) / static_cast<float>(windowHeight);
        }
    }
    int pickX = static_cast<int>(mouseX);
    int pickY = static_cast<int>(mouseY);

    CKMessageType msgType = (!dblClk) ? m_MsgClick : m_MsgDoubleClick;

#if CKVERSION == 0x13022002
    CKPOINT ckpt = {pickX, pickY};
    CKPICKRESULT res;
    CKObject *obj = m_RenderContext->Pick(ckpt, &res, FALSE);
    if (obj && CKIsChildClassOf(obj, CKCID_BEOBJECT))
        m_MessageManager->SendMessageSingle(msgType, (CKBeObject *)obj, NULL);
    if (res.Sprite)
    {
        CKObject *sprite = m_CKContext->GetObject(res.Sprite);
        if (sprite)
            m_MessageManager->SendMessageSingle(msgType, (CKBeObject *)sprite, NULL);
    }
#else
    VxIntersectionDesc desc;
    CKObject *obj = m_RenderContext->Pick(pickX, pickY, &desc);
    if (obj && CKIsChildClassOf(obj, CKCID_BEOBJECT))
        m_MessageManager->SendMessageSingle(msgType, (CKBeObject *)obj);
    if (desc.Sprite)
        m_MessageManager->SendMessageSingle(msgType, (CKBeObject *)desc.Sprite);
#endif
}


void CGamePlayer::OnExceptionCMO()
{
    CLogger::Get().Error("Exception in the CMO - Abort");
    OnExitToSystem();
}

void CGamePlayer::OnReturn()
{
    XString filename = m_GameInfo->fileName;
    if (!Load(filename.CStr()))
    {
        OnClose();
        return;
    }

    Play();
}

bool CGamePlayer::OnLoadCMO(const char *filename)
{
    return Load(filename);
}

void CGamePlayer::OnExitToSystem()
{
    bool fullscreen = m_Config.fullscreen;
    OnStopFullscreen();
    m_Config.fullscreen = fullscreen;
    OnClose();
}

void CGamePlayer::OnExitToTitle()
{
}

int CGamePlayer::OnChangeScreenMode(int driver, int screenMode, const PlayerDisplayModeEntry *request)
{
    // A resize cannot replace the native device or its SDL window type.
    if (driver != m_Config.driver)
    {
        CLogger::Get().Warn("Changing render driver requires restarting Player.");
        return 0;
    }
    int width, height, bpp;
    if (!GetDisplayMode(width, height, bpp, driver, screenMode))
    {
        CLogger::Get().Error("Failed to change screen mode.");
        return 0;
    }

    // Synch to Screen re-applies the selected mode at startup. Re-selecting
    // the same mode should not overwrite a custom widescreen window size.
    if (!request && m_Config.widescreen && !m_Config.fullscreen && screenMode == m_Config.screenMode &&
        (width != m_Config.width || height != m_Config.height))
        return 1;

    if (request)
    {
        // The desktop mode can be just the menu selection for a custom window.
        width = request->width;
        height = request->height;
    }
    const bp_uint64_t revision = m_HostService.ModeRevision();
    bool fullscreen = m_Config.fullscreen;
    if (fullscreen)
        OnStopFullscreen();

    ClipCursor();
    int actualWidth = m_Config.width, actualHeight = m_Config.height;
    if (!ApplyWindowSize(m_SdlWindow, width, height, actualWidth, actualHeight))
    {
        m_HostService.WindowResized(actualWidth, actualHeight);
        if (fullscreen) OnGoFullscreen();
        return 0;
    }

    m_Config.screenMode = screenMode;
    m_Config.width = width;
    m_Config.height = height;
    m_Config.bpp = bpp;

    InterfaceManager *im = (InterfaceManager *)m_CKContext->GetManagerByGuid(TT_INTERFACE_MANAGER_GUID);
    if (im)
    {
        im->SetDriver(m_Config.driver);
        im->SetScreenMode(m_Config.screenMode);
    }

    int pixelWidth = m_Config.width;
    int pixelHeight = m_Config.height;
    GetWindowPixelSize(m_SdlWindow, m_MainWindow, m_Config.width, m_Config.height, pixelWidth, pixelHeight);
    const CKERROR status = m_RenderContext->Resize(0, 0, pixelWidth, pixelHeight, VX_RESIZE_NOMOVE);
    if (fullscreen)
        OnGoFullscreen();

    const bool applied = status == CK_OK && (!fullscreen || IsRenderFullscreen());
    if (applied && !request)
        m_HostService.CommitWindowMode(revision);
    return applied;
}

void CGamePlayer::OnGoFullscreen()
{
    Pause();

    ReleaseCursorClip();

    m_Config.fullscreen = true;
    const bool borderless = ApplyBorderlessFullscreen(m_SdlWindow, true);
    if (!borderless)
        CLogger::Get().Warn("Failed to enter borderless fullscreen: %s", SDL_GetError());

    if (borderless && GoFullscreen())
    {
        m_HostService.NotifyDisplayChanged(false);

        if (m_SdlWindow)
        {
            SDL_ShowWindow(m_SdlWindow);
            SDL_RaiseWindow(m_SdlWindow);
        }
    }
    else
    {
        m_Config.fullscreen = false;
        RestoreDisplayMode();
        SetWindowedWindowStyle();
    }

    Play();
}

void CGamePlayer::OnStopFullscreen()
{
    Pause();

    bool fullscreen = m_Config.fullscreen || IsRenderFullscreen();
    const int windowedWidth = m_Config.width;
    const int windowedHeight = m_Config.height;
    if (StopFullscreen())
    {
        m_HostService.NotifyDisplayChanged(false);

        if (fullscreen)
        {
            RestoreDisplayMode();
            m_Config.width = windowedWidth;
            m_Config.height = windowedHeight;
            SetWindowedWindowStyle();
            int pixelWidth = m_Config.width;
            int pixelHeight = m_Config.height;
            GetWindowPixelSize(m_SdlWindow, m_MainWindow, m_Config.width, m_Config.height, pixelWidth, pixelHeight);
            if (m_RenderContext &&
                (m_RenderContext->GetWidth() != pixelWidth || m_RenderContext->GetHeight() != pixelHeight))
            {
                m_RenderContext->Resize(0, 0, pixelWidth, pixelHeight, VX_RESIZE_NOMOVE);
            }
        }

        if (m_SdlWindow)
        {
            SDL_ShowWindow(m_SdlWindow);
            SDL_RaiseWindow(m_SdlWindow);
        }
    }

    ClipCursor();

    Play();
}

void CGamePlayer::OnSwitchFullscreen()
{
    if (m_State == eInitial)
        return;

    m_HostService.SetUserFullscreen(!IsRenderFullscreen());
}
