#include "HostApi.h"
#include "CKAll.h"
#include "CmdlineParser.h"
#include "PlayerOptions.h"
#include "WindowSize.h"
#include "XPathText.h"
#include "InstallerFixture.h"

#include <SDL3/SDL.h>
#include <gtest/gtest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>

typedef std::filesystem::path HostTestPath;

static HostTestPath HostTempDirectory(const char *prefix)
{
    char name[80];
    SDL_snprintf(name, sizeof(name), "%s%llu", prefix, (unsigned long long)SDL_GetTicksNS());
    return std::filesystem::temp_directory_path() / name;
}

class HostTestWindow
{
public:
    explicit HostTestWindow(SDL_Window *window) : m_Window(window) {}
    ~HostTestWindow() { SDL_DestroyWindow(m_Window); }
    SDL_Window *Get() const { return m_Window; }

private:
    HostTestWindow(const HostTestWindow &);
    HostTestWindow &operator=(const HostTestWindow &);
    SDL_Window *m_Window;
};

class MockHostRuntime : public IPlayerHostRuntime
{
public:
    struct MockDriver
    {
        XText name;
        XText desc;
        unsigned int flags = 1;
        XBuffer<PlayerDisplayModeEntry> modes;
    };

    MockHostRuntime()
    {
        MockDriver d0;
        d0.name = "Primary Display Driver";
        d0.desc = "Direct3D HAL";
        d0.modes = {
            { 0, 640, 480, 8, 60 },
            { 1, 640, 480, 16, 60 },
            { 2, 640, 480, 32, 60 },
            { 3, 640, 480, 32, 75 },
            { 4, 1920, 1080, 32, 60 },
            { 5, 1920, 1080, 32, 144 },
        };
        drivers.PushBack(d0);

        MockDriver d1;
        d1.name = "Secondary GPU";
        d1.desc = "Direct3D HAL 2";
        d1.modes = {
            { 0, 1280, 720, 32, 60 },
            { 1, 1920, 1080, 32, 120 },
        };
        drivers.PushBack(d1);

        runtimeConfig.driver = 0;
        runtimeConfig.width = 640;
        runtimeConfig.height = 480;
        runtimeConfig.bpp = 32;
        runtimeConfig.screenMode = 3;
        persistentConfig = runtimeConfig;
    }

    CGameConfig &GetRuntimeConfig() override { return runtimeConfig; }
    const CGameConfig &GetRuntimeConfig() const override { return runtimeConfig; }
    CGameConfig &GetPersistentConfig() override { return persistentConfig; }
    const CGameConfig &GetPersistentConfig() const override { return persistentConfig; }

    void *GetMainWindowHandle() const override { return reinterpret_cast<void *>(static_cast<uintptr_t>(0x1234)); }
    void *GetRenderWindowHandle() const override { return reinterpret_cast<void *>(static_cast<uintptr_t>(0x5678)); }
    bool IsRenderFullscreen() const override { return renderFullscreen; }
    bool IsWindowFocused() const override { return windowFocused; }
    bool IsModalDialogOpen() const override { return modalDialogOpen; }
    bool IsRestartSupported() const override { return restartSupported; }
    bool IsRestartScheduled() const override { return restartScheduled; }
    XText GetExecutablePath() const override { return executablePath; }

    int GetDriverCount() const override { return static_cast<int>(drivers.Size()); }

    bool GetDriverInfo(int driverIndex, XText &outName, XText &outDesc,
                       int &outRawModeCount, unsigned int &outFlags) const override
    {
        if (driverIndex < 0 || driverIndex >= static_cast<int>(drivers.Size()))
            return false;
        outName = drivers[driverIndex].name;
        outDesc = drivers[driverIndex].desc;
        outRawModeCount = static_cast<int>(drivers[driverIndex].modes.Size());
        outFlags = drivers[driverIndex].flags;
        return true;
    }

    bool GetRawDisplayModes(int driverIndex, XBuffer<PlayerDisplayModeEntry> &outModes) const override
    {
        if (driverIndex < 0 || driverIndex >= static_cast<int>(drivers.Size()))
            return false;
        outModes = drivers[driverIndex].modes;
        return true;
    }

    int desktopWidth = 1920;
    int desktopHeight = 1080;

    bool GetDesktopSize(int &width, int &height) const override
    {
        width = desktopWidth;
        height = desktopHeight;
        return true;
    }

    bool GetFullscreenSize(int &width, int &height) const override
    {
        return ReadBorderlessSize(window, width, height);
    }

    void ApplyVerbose(bool verbose) override
    {
        ++verboseApplyCount;
        lastVerbose = verbose;
    }

    void ApplyClipCursor(bool enabled) override
    {
        ++clipCursorApplyCount;
        lastClipCursor = enabled;
    }

    void ApplyWindowedStyle() override
    {
        ++windowStyleApplyCount;
    }

    bool ApplyWindowPosition(int x, int y, bool center, int &outActualX, int &outActualY) override
    {
        ++windowPosApplyCount;
        lastPosCenter = center;
        if (center || x == BP_WINDOW_COORD_AUTO || y == BP_WINDOW_COORD_AUTO)
        {
            outActualX = 640;
            outActualY = 300;
        }
        else
        {
            outActualX = x;
            outActualY = y;
        }
        return true;
    }

    bool ApplyDisplayTransition(int driver, const PlayerDisplayModeEntry *mode,
                                bool changeFullscreen, bool targetFullscreen,
                                XText &outError) override
    {
        ++displayTransitionCount;
        depthAtDispatch = runtimeConfig.bpp;
        if (duringTransition)
        {
            const BP_DisplayInterface *display = duringTransition;
            duringTransition = NULL;
            BP_DisplayApplyRequest request{};
            request.StructSize = sizeof(request);
            request.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
            request.FullScreen = 0;
            EXPECT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
        }
        if (failNextDisplayTransition)
        {
            failNextDisplayTransition = false;
            outError = "Simulated display device failure";
            return false;
        }
        if (mode && mode->nativeModeIndex >= 0 && driver >= 0 && driver < static_cast<int>(drivers.Size()))
        {
            for (const PlayerDisplayModeEntry &m : drivers[driver].modes)
            {
                if (m.nativeModeIndex == mode->nativeModeIndex)
                {
                    runtimeConfig.driver = driver;
                    runtimeConfig.screenMode = mode->nativeModeIndex;
                    runtimeConfig.width = mode->width;
                    runtimeConfig.height = mode->height;
                    runtimeConfig.bpp = mode->bpp;
                    if (window && !ApplyWindowSize(window, mode->width, mode->height,
                                                   runtimeConfig.width, runtimeConfig.height))
                        return false;
                    break;
                }
            }
        }
        if (changeFullscreen)
        {
            if (useBorderlessWindow && !ApplyBorderlessFullscreen(window, targetFullscreen))
            {
                outError = SDL_GetError();
                return false;
            }
            runtimeConfig.fullscreen = targetFullscreen;
            renderFullscreen = targetFullscreen;
        }
        return true;
    }

    bool ScheduleRestart(bp_uint32_t restartFlags) override
    {
        restartScheduled = true;
        lastRestartFlags = restartFlags;
        return true;
    }

    SDL_Window *window = nullptr;
    bool useBorderlessWindow = false;
    CGameConfig runtimeConfig;
    CGameConfig persistentConfig;
    XBuffer<MockDriver> drivers;
    bool renderFullscreen = false;
    bool windowFocused = true;
    bool modalDialogOpen = false;
    bool restartSupported = false;
    bool restartScheduled = false;
    bool failNextDisplayTransition = false;
    bp_uint32_t lastRestartFlags = 0;
    XText executablePath = "C:\\Ballance\\Bin\\Player.exe";

    int verboseApplyCount = 0;
    bool lastVerbose = false;
    int clipCursorApplyCount = 0;
    bool lastClipCursor = false;
    int windowStyleApplyCount = 0;
    int windowPosApplyCount = 0;
    bool lastPosCenter = false;
    const BP_DisplayInterface *duringTransition = NULL;
    int displayTransitionCount = 0;
    int depthAtDispatch = 0;
};

BP_SettingValue MakeBool(bool v)
{
    BP_SettingValue val{};
    val.Type = BP_VALUE_BOOL;
    val.Data.BoolValue = v ? 1 : 0;
    return val;
}

BP_SettingValue MakeInt(int v)
{
    BP_SettingValue val{};
    val.Type = BP_VALUE_INT;
    val.Data.IntValue = v;
    return val;
}

class HostApiTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ASSERT_TRUE(SDL_Init(0));
        EXPECT_TRUE(std::filesystem::is_regular_file(std::filesystem::u8path(PlayerHostSession::ExecutablePath().CStr())));
        tempDir = HostTempDirectory("bp_host_api_test_");
        std::filesystem::create_directories(tempDir);
        iniPath = XPathText(tempDir / "Player.ini");
        PlayerHostSession::Active().paths[BP_PATH_CONFIG] = iniPath;
        runtime.runtimeConfig.SetPath(eConfigPath, iniPath.CStr());
        runtime.persistentConfig.SetPath(eConfigPath, iniPath.CStr());
        ASSERT_TRUE(runtime.persistentConfig.SaveToIni());
        runtime.runtimeConfig.LoadFromIni();
        runtime.persistentConfig.LoadFromIni();

        service.Attach(&runtime, nullptr, 0);
        service.RegisterActive();

        const void *rawHost = nullptr;
        const void *rawConfig = nullptr;
        const void *rawDisplay = nullptr;
        ASSERT_EQ(BP_GetHostInterface(BP_HOST_INTERFACE_ID, BP_HOST_INTERFACE_MAJOR, &rawHost), BP_OK);
        ASSERT_EQ(BP_GetHostInterface(BP_CONFIG_INTERFACE_ID, BP_CONFIG_INTERFACE_MAJOR, &rawConfig), BP_OK);
        ASSERT_EQ(BP_GetHostInterface(BP_DISPLAY_INTERFACE_ID, BP_DISPLAY_INTERFACE_MAJOR, &rawDisplay), BP_OK);
        host = static_cast<const BP_HostInterface *>(rawHost);
        config = static_cast<const BP_ConfigInterface *>(rawConfig);
        display = static_cast<const BP_DisplayInterface *>(rawDisplay);
    }

    void TearDown() override
    {
        service.UnregisterActive();
        PlayerHostSession::Active().Clear();
        SDL_Quit();
        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);
    }

    std::filesystem::path tempDir;
    XText iniPath;
    MockHostRuntime runtime;
    PlayerHostService service;
    const BP_HostInterface *host = nullptr;
    const BP_ConfigInterface *config = nullptr;
    const BP_DisplayInterface *display = nullptr;
};

static int SDLCALL QueryHostOnWorker(void *)
{
    const void *iface = NULL;
    return BP_GetHostInterface(BP_HOST_INTERFACE_ID, 1, &iface);
}

static int CurrentMode(const BP_DisplayInterface *display, int driver, BP_DisplayModeFilter filter)
{
    bp_uint32_t count = 0;
    EXPECT_EQ(display->GetDisplayModeCount(driver, filter, &count), BP_OK);
    int current = -1;
    for (bp_uint32_t i = 0; i < count; ++i)
    {
        BP_DisplayModeInfo mode{};
        mode.StructSize = sizeof(mode);
        EXPECT_EQ(display->GetDisplayModeInfo(driver, i, filter, &mode), BP_OK);
        if (mode.Flags & BP_DISPLAY_MODE_CURRENT)
        {
            EXPECT_EQ(current, -1);
            current = mode.NativeModeIndex;
        }
    }
    return current;
}

TEST_F(HostApiTest, EntryPointValidationAndThreadCheck)
{
    const void *iface = nullptr;
    EXPECT_EQ(BP_GetHostInterface(nullptr, 1, &iface), BP_ERROR_INVALID_ARGUMENT);
    EXPECT_EQ(BP_GetHostInterface(BP_HOST_INTERFACE_ID, 1, nullptr), BP_ERROR_INVALID_ARGUMENT);
    EXPECT_EQ(BP_GetHostInterface("unknown.iface", 1, &iface), BP_ERROR_NOT_FOUND);
    EXPECT_EQ(BP_GetHostInterface(BP_HOST_INTERFACE_ID, 99, &iface), BP_ERROR_VERSION_MISMATCH);

    int bgResult = BP_OK;
    SDL_Thread *worker = SDL_CreateThread(QueryHostOnWorker, "QueryHost", NULL);
    ASSERT_TRUE(worker != NULL);
    SDL_WaitThread(worker, &bgResult);
    EXPECT_EQ(bgResult, BP_ERROR_WRONG_THREAD);

    service.UnregisterActive();
    EXPECT_EQ(BP_GetHostInterface(BP_HOST_INTERFACE_ID, 1, &iface), BP_ERROR_NOT_READY);
}

TEST_F(HostApiTest, HostInfoPathsAndRestart)
{
    BP_HostInfo info{};
    info.StructSize = sizeof(info);
    ASSERT_EQ(host->GetHostInfo(&info), BP_OK);
    EXPECT_STREQ(host->Header.InterfaceId, "player.host");
    EXPECT_EQ(host->Header.MinorVersion, 0);
    EXPECT_EQ(host->Header.StructSize, BP_HOST_INTERFACE_1_0_SIZE);
    EXPECT_TRUE(BP_IFACE_HAS(host, BP_HostInterface, CompleteCleanup));
    EXPECT_NE(std::strstr(host->GetCapabilities(), "\"installationLock\":1"), nullptr);
    EXPECT_EQ(host->HasInstallationLock(), 0);
    EXPECT_STREQ(info.HostName, "BallancePlayer");
    EXPECT_NE(info.Capabilities & BP_HOST_CAP_CONFIG, 0u);
    EXPECT_NE(info.Capabilities & BP_HOST_CAP_DISPLAY, 0u);
    EXPECT_EQ(info.Capabilities & BP_HOST_CAP_RESTART, 0u);
    EXPECT_EQ(info.MainThreadId, static_cast<bp_uint32_t>(SDL_GetCurrentThreadID()));

    size_t reqLen = 0;
    EXPECT_EQ(host->GetPath(BP_PATH_CONFIG, nullptr, 10, &reqLen), BP_ERROR_INVALID_ARGUMENT);
    ASSERT_EQ(host->GetPath(BP_PATH_CONFIG, nullptr, 0, &reqLen), BP_OK);
    EXPECT_EQ(reqLen, iniPath.Size());

    char tiny[4] = {};
    size_t reportedLen = 0;
    EXPECT_EQ(host->GetPath(BP_PATH_CONFIG, tiny, sizeof(tiny), &reportedLen), BP_ERROR_BUFFER_TOO_SMALL);
    EXPECT_EQ(reportedLen, iniPath.Size());
    EXPECT_EQ(tiny[3], '\0');

    XBuffer<char> fullBuf(reqLen + 1, '\0');
    ASSERT_EQ(host->GetPath(BP_PATH_CONFIG, fullBuf.Data(), fullBuf.Size(), &reportedLen), BP_OK);
    EXPECT_EQ(XText(fullBuf.Data()), iniPath);

    BP_RestartRequest req{};
    req.StructSize = sizeof(req);
    req.Flags = BP_RESTART_DROP_RUNTIME_CLI_ARGS;
    EXPECT_EQ(host->RequestRestart(&req), BP_ERROR_UNSUPPORTED);
    EXPECT_FALSE(runtime.restartScheduled);
}

TEST_F(HostApiTest, SchemaCoversAllSettingsAndChoices)
{
    bp_uint32_t catCount = 0;
    ASSERT_EQ(config->GetCategoryCount(&catCount), BP_OK);
    EXPECT_EQ(catCount, 4u);

    bp_uint32_t widescreen = 0;
    ASSERT_EQ(config->FindSetting("Graphics", "Widescreen", &widescreen), BP_OK);
    bp_uint32_t settingCount = 0;
    ASSERT_EQ(config->GetSettingCount(&settingCount), BP_OK);
    EXPECT_EQ(settingCount, static_cast<bp_uint32_t>(CGameConfig::eFieldCount));

    bp_uint32_t hudIdx = 0;
    ASSERT_EQ(config->FindSetting("Game", "FixLifeHud", &hudIdx), BP_OK);

    bp_uint32_t langIdx = 0;
    ASSERT_EQ(config->FindSetting("Game", "Language", &langIdx), BP_OK);
    BP_SettingSchema schema{};
    schema.StructSize = sizeof(schema);
    ASSERT_EQ(config->GetSettingSchema(langIdx, &schema), BP_OK);
    EXPECT_EQ(schema.Semantic, BP_SEMANTIC_CHOICE);
    EXPECT_EQ(schema.ChoiceCount, 5u);

    BP_SettingChoice choice{};
    choice.StructSize = sizeof(choice);
    ASSERT_EQ(config->GetChoiceInfo(langIdx, 1, &choice), BP_OK);
    EXPECT_EQ(choice.Value, 1);
    EXPECT_STREQ(choice.Key, "en");
    EXPECT_STREQ(choice.Label, "English");
}

TEST_F(HostApiTest, FineGrainedBaseValueAvoidsSpuriousMoveConflict)
{
    // Simulate WM_MOVE changing X/Y externally while user edits Borderless.
    runtime.runtimeConfig.posX = 120;
    runtime.persistentConfig.posX = 120;
    service.NotifyConfigChanged();

    BP_ConfigEdit edit{};
    edit.StructSize = sizeof(edit);
    edit.HasBaseValue = 1;
    edit.Section = "Window";
    edit.Key = "Borderless";
    edit.BaseValue = MakeBool(false);
    edit.NewValue = MakeBool(true);

    BP_ConfigApplyRequest req{};
    req.StructSize = sizeof(req);
    req.Flags = BP_APPLY_DEFAULT;
    req.ExpectedSchemaRevision = 1;
    req.ExpectedValueRevision = 0; // Fine-grained per-edit CAS
    req.Edits = &edit;
    req.EditCount = 1;

    BP_ConfigApplyResult res{};
    res.StructSize = sizeof(res);
    ASSERT_EQ(config->ApplyEdits(&req, &res), BP_OK);
    EXPECT_EQ(res.SavedToDisk, 1);
    EXPECT_EQ(res.DeferredCount, 1u);
    EXPECT_TRUE(runtime.persistentConfig.borderless);

    service.DrainPendingActions();
    EXPECT_EQ(runtime.windowStyleApplyCount, 1);

    // Now attempting to apply with stale BaseValue=false must conflict!
    EXPECT_EQ(config->ApplyEdits(&req, &res), BP_ERROR_CONFLICT);
    EXPECT_EQ(res.FailedEditIndex, 0u);
}

TEST_F(HostApiTest, RestartRequiredClearsWhenRevertedToStartupValue)
{
    BP_ConfigEdit edit{};
    edit.StructSize = sizeof(edit);
    edit.Section = "Game";
    edit.Key = "SkipOpening";
    edit.NewValue = MakeBool(true);

    BP_ConfigApplyRequest req{};
    req.StructSize = sizeof(req);
    req.Edits = &edit;
    req.EditCount = 1;

    BP_ConfigApplyResult res{};
    res.StructSize = sizeof(res);
    ASSERT_EQ(config->ApplyEdits(&req, &res), BP_OK);
    EXPECT_EQ(res.RestartRequired, 1);
    EXPECT_EQ(res.RestartPendingCount, 1u);

    // Revert back to startup value (false)
    edit.NewValue = MakeBool(false);
    ASSERT_EQ(config->ApplyEdits(&req, &res), BP_OK);
    EXPECT_EQ(res.RestartRequired, 0);
    EXPECT_EQ(res.RestartPendingCount, 0u);
}

TEST_F(HostApiTest, ShutdownModePersistsWithoutDeferredActions)
{
    service.BeginShutdown();

    BP_ConfigEdit edit{};
    edit.StructSize = sizeof(edit);
    edit.Section = "Window";
    edit.Key = "Borderless";
    edit.NewValue = MakeBool(true);

    BP_ConfigApplyRequest req{};
    req.StructSize = sizeof(req);
    req.Edits = &edit;
    req.EditCount = 1;

    BP_ConfigApplyResult res{};
    res.StructSize = sizeof(res);
    ASSERT_EQ(config->ApplyEdits(&req, &res), BP_OK);
    EXPECT_EQ(res.SavedToDisk, 1);
    EXPECT_EQ(res.DeferredCount, 0u);

    CGameConfig verify;
    verify.LoadFromIni(iniPath.CStr());
    EXPECT_TRUE(verify.borderless);
}

TEST_F(HostApiTest, WindowNegativeCoordsAndAutoCenter)
{
    BP_ConfigEdit edits[2] = {};
    edits[0].StructSize = sizeof(BP_ConfigEdit);
    edits[0].Section = "Window";
    edits[0].Key = "X";
    edits[0].NewValue = MakeInt(-800);
    edits[1].StructSize = sizeof(BP_ConfigEdit);
    edits[1].Section = "Window";
    edits[1].Key = "Y";
    edits[1].NewValue = MakeInt(-200);

    BP_ConfigApplyRequest req{};
    req.StructSize = sizeof(req);
    req.Edits = edits;
    req.EditCount = 2;

    ASSERT_EQ(config->ApplyEdits(&req, nullptr), BP_OK);
    service.DrainPendingActions();
    EXPECT_EQ(runtime.persistentConfig.posX, -800);
    EXPECT_EQ(runtime.persistentConfig.posY, -200);

    // Now test auto-center sentinel
    edits[0].NewValue = MakeInt(BP_WINDOW_COORD_AUTO);
    edits[1].NewValue = MakeInt(BP_WINDOW_COORD_AUTO);
    ASSERT_EQ(config->ApplyEdits(&req, nullptr), BP_OK);
    service.DrainPendingActions();
    EXPECT_TRUE(runtime.lastPosCenter);
    EXPECT_EQ(runtime.persistentConfig.posX, 640);
    EXPECT_EQ(runtime.persistentConfig.posY, 300);
}

TEST_F(HostApiTest, DisplayEnumerationDedupFocusDeferralAndRestartHonesty)
{
    bp_uint32_t driverCount = 0;
    ASSERT_EQ(display->GetDriverCount(&driverCount), BP_OK);
    EXPECT_EQ(driverCount, 2u);

    bp_uint32_t allModes = 0;
    bp_uint32_t dedupModes = 0;
    ASSERT_EQ(display->GetDisplayModeCount(0, BP_DISPLAY_MODE_FILTER_ALL, &allModes), BP_OK);
    ASSERT_EQ(display->GetDisplayModeCount(0, BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ, &dedupModes), BP_OK);
    EXPECT_EQ(allModes, 5u);   // 8-bit excluded
    EXPECT_EQ(dedupModes, 3u); // 640x480x16@60, 640x480x32@75, 1920x1080x32@144

    BP_DisplayModeInfo hdMode{};
    hdMode.StructSize = sizeof(hdMode);
    ASSERT_EQ(display->GetDisplayModeInfo(0, 2, BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ, &hdMode), BP_OK);
    EXPECT_EQ(hdMode.Width, 1920);
    EXPECT_EQ(hdMode.Height, 1080);
    EXPECT_EQ(hdMode.RefreshRate, 144);
    EXPECT_NE(hdMode.Flags & BP_DISPLAY_MODE_WIDESCREEN, 0u);
    EXPECT_NE(hdMode.Flags & BP_DISPLAY_MODE_HIGH_RES, 0u);

    // Windowed driver switch must honestly report RestartRequired = 1
    BP_DisplayApplyRequest req{};
    req.StructSize = sizeof(req);
    req.FieldMask = BP_DISPLAY_FIELD_DRIVER | BP_DISPLAY_FIELD_MODE;
    req.Driver = 1;
    req.Width = 1920;
    req.Height = 1080;
    req.Bpp = 32;

    BP_DisplayApplyResult res{};
    res.StructSize = sizeof(res);
    ASSERT_EQ(display->ApplyDisplay(&req, &res), BP_OK);
    EXPECT_EQ(res.RestartRequired, 1);
    EXPECT_EQ(res.Deferred, 0);
    EXPECT_TRUE(runtime.persistentConfig.rasterizer.IsEmpty());
    service.DrainPendingActions();
    EXPECT_EQ(runtime.displayTransitionCount, 0);

    // Entering fullscreen while unfocused stays deferred until focus returns
    runtime.windowFocused = false;
    BP_DisplayApplyRequest fsReq{};
    fsReq.StructSize = sizeof(fsReq);
    fsReq.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    fsReq.FullScreen = 1;
    ASSERT_EQ(display->ApplyDisplay(&fsReq, &res), BP_OK);
    EXPECT_EQ(res.RestartRequired, 1);
    EXPECT_EQ(res.Deferred, 1);

    service.DrainPendingActions();
    EXPECT_EQ(runtime.displayTransitionCount, 0);

    runtime.windowFocused = true;
    service.DrainPendingActions();
    EXPECT_EQ(runtime.displayTransitionCount, 1);
    EXPECT_TRUE(runtime.renderFullscreen);
}

TEST_F(HostApiTest, ResetDefaultsFallsBackWhen640x480Missing)
{
    // Remove all 640x480 modes from driver 0 (simulating modern EDID)
    runtime.drivers[0].modes = {
        { 0, 1280, 720, 32, 60 },
        { 1, 1920, 1080, 32, 60 },
    };
    runtime.runtimeConfig.width = 1920;
    runtime.runtimeConfig.height = 1080;
    runtime.persistentConfig.width = 1920;
    runtime.persistentConfig.height = 1080;

    BP_ConfigApplyResult res{};
    res.StructSize = sizeof(res);
    ASSERT_EQ(config->ResetDefaults("Graphics", BP_APPLY_DEFAULT, &res), BP_OK);
    EXPECT_EQ(runtime.persistentConfig.width, 1280);
    EXPECT_EQ(runtime.persistentConfig.height, 720);
    EXPECT_EQ(runtime.persistentConfig.bpp, 32);
}

TEST(Installation, LocationAndPhysicalLockContinuity)
{
    const HostTestPath base = HostTempDirectory("bp-lock-");
    std::filesystem::create_directories(base / "a");
    std::filesystem::create_directories(base / "b");
    HostTestPath component = base / "shared/plugins";
    {
        PlayerInstallation read;
        read.Acquire(XPathText((base / "a")).CStr(), {XPathText(component)});
        ASSERT_TRUE(read);
        ASSERT_FALSE(InstallerFixture::TryUse({component, base / "b"}, true));
        ASSERT_FALSE(std::filesystem::exists(component));
        ASSERT_TRUE(InstallerFixture::TryUse({base / "b"}, true));
    }
    std::filesystem::path marker;
    {
        InstallerFixture::Use install = InstallerFixture::TryUse({component, base / "a"}, true);
        ASSERT_TRUE(install);
        ASSERT_TRUE(std::filesystem::is_directory(component));
        PlayerInstallation blocked;
        blocked.Acquire(XPathText((base / "b")).CStr(), {XPathText((component / "."))});
        EXPECT_FALSE(blocked);
        marker = install.markers[install.markers.Size() - 1];
        std::ofstream(marker) << "unfinished";
    }
    PlayerInstallation interrupted;
    EXPECT_THROW(interrupted.Acquire(XPathText((base / "a")).CStr(), {XPathText(component)}), std::runtime_error);
    ASSERT_TRUE(InstallerFixture::TryUse({component, base / "a"}, true, true));
    std::filesystem::remove_all(base);
}

TEST(Installation, Utf8ComponentsShareTheInstallerLease)
{
    const HostTestPath base = HostTempDirectory("player-utf8-");
    const HostTestPath root = base / std::filesystem::u8path(u8"player-\u8def\u5f84-\U0001f3ae");
    const HostTestPath component = root / std::filesystem::u8path(u8"\u6a21\u5757") / "Shared";
    std::filesystem::create_directories(component);
    PlayerInstallation reader;
    reader.Acquire(XPathText(root, true).CStr(), {XPathText(component, true)}, true);
    ASSERT_TRUE(reader);
    EXPECT_EQ(std::filesystem::u8path(reader.gameRoot.CStr()), std::filesystem::canonical(root));
    EXPECT_FALSE(InstallerFixture::TryUse({component}, true));
    reader.Release();
    EXPECT_TRUE(InstallerFixture::TryUse({component}, true));
    std::filesystem::remove_all(base);
}

static bp_int32_t BP_CDECL WaitOneStep(void *data)
{
    return ++*static_cast<int *>(data) == 1 ? BP_ERROR_BUSY : BP_OK;
}

static void BP_CDECL ExitDuringCleanup(void *data)
{
    ++*static_cast<int *>(data);
    PlayerLifecycleExit();
}

TEST_F(HostApiTest, Lifecycle)
{
    ASSERT_TRUE(BP_IFACE_HAS(host, BP_HostInterface, CompleteCleanup));
    PlayerInstallation &use = PlayerHostSession::Active().installation;
    const HostTestPath dir = HostTempDirectory("player-p3-");
    std::filesystem::create_directory(dir);
    use.Acquire(XPathText(dir).CStr(), {});
    ASSERT_TRUE(bool(use));
    int phase = 0;
    ASSERT_EQ(host->RegisterCleanup(&phase, WaitOneStep, ExitDuringCleanup), BP_OK);
    EXPECT_EQ(host->RegisterCleanup(&phase, WaitOneStep, ExitDuringCleanup), BP_ERROR_BUSY);
    EXPECT_FALSE(PlayerLifecycleReady());
    EXPECT_TRUE(PlayerLifecycleReady());
    PlayerLifecycleExit();
    PlayerLifecycleExit();
    EXPECT_EQ(phase, 3);
    EXPECT_EQ(host->CompleteCleanup(nullptr), BP_ERROR_INVALID_ARGUMENT);
    EXPECT_EQ(host->CompleteCleanup(&phase), BP_OK);
    PlayerLifecycleReleaseInstallation(use);
    EXPECT_TRUE(bool(InstallerFixture::TryUse({dir}, true)));
    std::filesystem::remove_all(dir);
}

static PlayerInstallation &TestInstallation()
{
    return PlayerHostSession::Active().installation;
}

struct StartupStep
{
    int &remaining;
    bool &slow;

    static bp_int32_t BP_CDECL Run(void *data)
    {
        StartupStep &step = *static_cast<StartupStep *>(data);
        if (step.slow)
        {
            step.slow = false;
            SDL_Delay(250);
        }
        return step.remaining-- > 0 ? BP_ERROR_BUSY : BP_OK;
    }

    static void BP_CDECL Notify(void *) {}
};

TEST_F(HostApiTest, StartupAndResetExcludeBarrierWaitFromFirstGameFrame)
{
    ASSERT_EQ(CKStartUp(), CK_OK);
    struct Engine
    {
        CKContext *ctx = nullptr;
        ~Engine() { if (ctx) CKCloseContext(ctx); CKShutdown(); }
    } engine;
    ASSERT_EQ(CKCreateContext(&engine.ctx, nullptr, 0, CK_CONFIG_DISABLEDINPUT | CK_CONFIG_DISABLEDSOUND), CK_OK);
    CKContext *ctx = engine.ctx;
    CKLevel *level = static_cast<CKLevel *>(ctx->CreateObject(CKCID_LEVEL));
    ASSERT_NE(level, nullptr);
    ctx->SetCurrentLevel(level);
    CKTimeManager *clock = ctx->GetTimeManager();
    PlayerInstallation &lease = TestInstallation();
    lease.Acquire(XPathText(tempDir).CStr(), {});
    ASSERT_TRUE(lease);
    int remaining = 0;
    bool slow = false;
    StartupStep startup = {remaining, slow};
    ASSERT_EQ(host->RegisterCleanup(&startup, StartupStep::Run, StartupStep::Notify), BP_OK);
    for (int delay : {0, 250, 500, 1000})
    {
        SCOPED_TRACE(delay);
        PlayerLifecycleResetForStartup(ctx);
        EXPECT_EQ(ctx->Play(), CK_OK);
        slow = delay == 250; // First callback completes without BUSY after Reset.
        remaining = delay > 250 ? 5 : 0;
        while (!PlayerLifecycleReady(clock))
        {
            EXPECT_FLOAT_EQ(clock->GetAbsoluteTime(), 0.0f);
            clock->ResetChronos(TRUE, TRUE);
            SDL_Delay(delay / 5);
        }
        clock->ResetChronos(FALSE, TRUE);
        EXPECT_EQ(ctx->Process(), CK_OK);
        EXPECT_LT(clock->GetLastDeltaTimeFree(), 100.0f);
        EXPECT_LT(clock->GetAbsoluteTime(), 100.0f);
        // Subsequent normal polls must not reset the clock every frame.
        SDL_Delay(25);
        EXPECT_TRUE(PlayerLifecycleReady(clock));
        EXPECT_EQ(ctx->Process(), CK_OK);
        EXPECT_GE(clock->GetLastDeltaTimeFree(), 15.0f);
        ctx->Pause();
        remaining = 1;
        EXPECT_FALSE(PlayerLifecycleReady(clock));
        EXPECT_TRUE(PlayerLifecycleReady(clock));
        EXPECT_TRUE(clock->IsPaused());
    }
    EXPECT_EQ(host->CompleteCleanup(&startup), BP_OK);
    PlayerLifecycleReleaseInstallation(lease);
}

TEST_F(HostApiTest, DriverSelectorRoundTripsWhenNativeOrderDiffers)
{
    DriverMap &map = service.Drivers();
    map.Add(0, "opengl", true);
    map.Add(1, "sdlgpu", false);
    runtime.persistentConfig.rasterizer.Clear();
    runtime.persistentConfig.driver = 0;
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.PersistentDriver, 1);
    bp_uint32_t index;
    ASSERT_EQ(config->FindSetting("Graphics", "Driver", &index), BP_OK);
    BP_SettingState setting{};
    setting.StructSize = sizeof(setting);
    ASSERT_EQ(config->GetSettingState(index, &setting), BP_OK);
    EXPECT_EQ(setting.PersistentValue.Data.IntValue, 1);

    BP_ConfigEdit edit{};
    edit.StructSize = sizeof(edit);
    edit.Section = "Graphics";
    edit.Key = "Driver";
    edit.HasBaseValue = 1;
    edit.BaseValue = MakeInt(1);
    edit.NewValue = MakeInt(0);
    BP_ConfigApplyRequest request{};
    request.StructSize = sizeof(request);
    request.EditCount = 1;
    request.Edits = &edit;
    ASSERT_EQ(config->ApplyEdits(&request, nullptr), BP_OK);
    CGameConfig disk;
    disk.LoadFromIni(iniPath.CStr());
    EXPECT_EQ(disk.driver, 1);
    EXPECT_STREQ(disk.rasterizer.CStr(), "opengl");
    EXPECT_EQ(map.Resolve(disk, -1), 0);

    BP_DisplayApplyRequest change{};
    change.StructSize = sizeof(change);
    change.FieldMask = BP_DISPLAY_FIELD_DRIVER | BP_DISPLAY_FIELD_MODE;
    change.Driver = 1;
    change.Width = 1920;
    change.Height = 1080;
    change.Bpp = 32;
    ASSERT_EQ(display->ApplyDisplay(&change, nullptr), BP_OK);
    disk.LoadFromIni(iniPath.CStr());
    EXPECT_EQ(disk.driver, 0);
    EXPECT_STREQ(disk.rasterizer.CStr(), "sdlgpu");
    EXPECT_EQ(map.Resolve(disk, -1), 1);
    DriverMap reordered;
    reordered.Add(0, "sdlgpu", false);
    reordered.Add(1, "opengl", true);
    EXPECT_EQ(reordered.Resolve(disk, -1), 0);
    disk.rasterizer = "auto";
    EXPECT_EQ(map.Resolve(disk, 1), 1);
}

TEST(DriverSelection, DuplicateNamesAndLateWebGpuUseLegacyFallback)
{
    DriverMap map;
    map.Add(0, "webgpu", false);
    map.Add(1, "opengl", true);
    map.Add(2, "sdlgpu", false);
    map.Add(3, "sdlgpu", false);
    CGameConfig saved;
    ASSERT_TRUE(map.Encode(3, saved));
    EXPECT_TRUE(saved.rasterizer.IsEmpty());
    EXPECT_EQ(saved.driver, 1);
    EXPECT_EQ(map.Resolve(saved, -1), 3);
    saved.driver = 2;
    EXPECT_EQ(map.Resolve(saved, -1), 1);
    saved.driver = 3;
    EXPECT_EQ(map.Resolve(saved, -1), 0);
    EXPECT_FALSE(map.Encode(4, saved));
}

TEST(DriverSelection, ExplicitSelectorsAreOverridesEvenWhenValuesMatch)
{
    for (const char *option : {"--video-driver 0", "--rasterizer sdlgpu"})
    {
        CGameConfig cfg;
        cfg.driver = 0;
        cfg.rasterizer = "sdlgpu";
        CmdlineParser parser(option);
        bool flags[CGameConfig::eFieldCount]{};
        ASSERT_TRUE(playeroptions::ApplyRuntimeOptions(cfg, parser, flags));
        EXPECT_TRUE(flags[CGameConfig::eField_driver]);
        EXPECT_FALSE(flags[CGameConfig::eField_width]);
    }
}

TEST_F(HostApiTest, CustomWindowUsesLogicalSizeAndResyncsRevisions)
{
    ASSERT_TRUE(SDL_InitSubSystem(SDL_INIT_VIDEO)) << SDL_GetError();
    HostTestWindow window(SDL_CreateWindow("Host size test", 640, 480, SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE));
    ASSERT_TRUE(window.Get()) << SDL_GetError();
    runtime.window = window.Get();
    runtime.runtimeConfig.widescreen = runtime.persistentConfig.widescreen = true;
    runtime.runtimeConfig.screenMode = 4;
    BP_DisplayApplyRequest edit{};
    edit.StructSize = sizeof(edit);
    edit.FieldMask = BP_DISPLAY_FIELD_MODE;
    edit.Width = 813;
    edit.Height = 507;
    edit.Bpp = 32;
    BP_DisplayApplyResult result{};
    result.StructSize = sizeof(result);
    ASSERT_EQ(display->ApplyDisplay(&edit, &result), BP_OK);
    EXPECT_EQ(result.ResolvedNativeModeIndex, 5);
    EXPECT_TRUE(result.Deferred);
    service.DrainPendingActions();
    int width, height;
    ASSERT_TRUE(SDL_GetWindowSize(window.Get(), &width, &height));
    EXPECT_EQ(width, 813);
    EXPECT_EQ(height, 507);
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.LastApplyStatus, BP_OK);
    EXPECT_EQ(state.Width, width);
    EXPECT_EQ(state.Height, height);
    EXPECT_EQ(state.NativeScreenMode, 5);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), -1);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ), -1);
    const bp_uint64_t old = state.Revision;
    BP_ConfigRevisions revisions{};
    revisions.StructSize = sizeof(revisions);
    ASSERT_EQ(config->GetRevisions(&revisions), BP_OK);
    bp_uint64_t before = revisions.ValueRevision;
    ASSERT_TRUE(SDL_SetWindowSize(window.Get(), 901, 531));
    ASSERT_TRUE(SDL_SyncWindow(window.Get()));
    ASSERT_TRUE(SDL_GetWindowSize(window.Get(), &width, &height));
    service.WindowResized(width, height);
    service.WindowResized(width, height);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.Width, 901);
    EXPECT_EQ(state.Height, 531);
    EXPECT_EQ(state.Revision, old + 1);
    ASSERT_EQ(config->GetRevisions(&revisions), BP_OK);
    EXPECT_EQ(revisions.ValueRevision, before + 1);
    edit.ExpectedRevision = old;
    EXPECT_EQ(display->ApplyDisplay(&edit, nullptr), BP_ERROR_CONFLICT);
    edit.ExpectedRevision = 0;
    edit.FieldMask |= BP_DISPLAY_FIELD_FULLSCREEN;
    edit.FullScreen = 1;
    EXPECT_EQ(display->ApplyDisplay(&edit, nullptr), BP_ERROR_OUT_OF_RANGE);
    runtime.window = nullptr;
}

TEST_F(HostApiTest, SplitChangesCannotInvalidateCustomWindowOnDisk)
{
    runtime.runtimeConfig.widescreen = runtime.persistentConfig.widescreen = true;
    BP_DisplayApplyRequest mode{};
    mode.StructSize = sizeof(mode);
    mode.FieldMask = BP_DISPLAY_FIELD_MODE;
    mode.Width = 813;
    mode.Height = 507;
    mode.Bpp = 32;
    ASSERT_EQ(display->ApplyDisplay(&mode, nullptr), BP_OK);
    service.DrainPendingActions();
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    const bp_uint64_t revision = state.Revision;
    mode.FullScreen = 1;
    mode.FieldMask |= BP_DISPLAY_FIELD_FULLSCREEN;
    EXPECT_EQ(display->ApplyDisplay(&mode, nullptr), BP_ERROR_OUT_OF_RANGE);
    mode.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    EXPECT_EQ(display->ApplyDisplay(&mode, nullptr), BP_ERROR_OUT_OF_RANGE);

    BP_ConfigEdit edit{};
    edit.StructSize = sizeof(edit);
    edit.Section = "Graphics";
    edit.Key = "FullScreen";
    edit.NewValue = MakeBool(true);
    BP_ConfigApplyRequest request{};
    request.StructSize = sizeof(request);
    request.Edits = &edit;
    request.EditCount = 1;
    EXPECT_EQ(config->ApplyEdits(&request, nullptr), BP_ERROR_OUT_OF_RANGE);
    edit.Key = "Widescreen";
    edit.NewValue = MakeBool(false);
    request.Flags = BP_APPLY_NO_LIVE;
    EXPECT_EQ(config->ApplyEdits(&request, nullptr), BP_ERROR_OUT_OF_RANGE);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.Revision, revision);
    EXPECT_FALSE(state.TransitionPending);
    CGameConfig disk;
    disk.LoadFromIni(iniPath.CStr());
    EXPECT_EQ(disk.width, 813);
    EXPECT_FALSE(disk.fullscreen);
    EXPECT_TRUE(disk.widescreen);
    PlayerDisplayModeEntry resolved{};
    EXPECT_TRUE(runtime.ResolveMode(disk, 0, resolved));

    // Switching to a supported mode and fullscreen together remains legal.
    mode.FieldMask |= BP_DISPLAY_FIELD_MODE;
    mode.Width = 640;
    mode.Height = 480;
    EXPECT_EQ(display->ApplyDisplay(&mode, nullptr), BP_OK);
}

TEST_F(HostApiTest, ValidateSavedAndPendingWindowIndependently)
{
    runtime.runtimeConfig.widescreen = true;
    runtime.persistentConfig.widescreen = false;
    BP_DisplayApplyRequest r{};
    r.StructSize = sizeof(r);
    r.FieldMask = BP_DISPLAY_FIELD_MODE;
    r.Width = 813;
    r.Height = 507;
    r.Bpp = 32;
    EXPECT_EQ(display->ApplyDisplay(&r, nullptr), BP_ERROR_OUT_OF_RANGE);
    r.ApplyFlags = BP_APPLY_NO_PERSIST;
    ASSERT_EQ(display->ApplyDisplay(&r, nullptr), BP_OK);
    r.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    r.FullScreen = 1;
    r.ApplyFlags = BP_APPLY_DEFAULT;
    EXPECT_EQ(display->ApplyDisplay(&r, nullptr), BP_ERROR_OUT_OF_RANGE);
    service.DrainPendingActions();
    EXPECT_EQ(runtime.runtimeConfig.width, 813);
    EXPECT_FALSE(runtime.renderFullscreen);
    EXPECT_FALSE(runtime.persistentConfig.fullscreen);
}

TEST_F(HostApiTest, RejectInvalidDepthAndReportResolvedDepth)
{
    BP_DisplayApplyRequest r{};
    r.StructSize = sizeof(r);
    r.FieldMask = BP_DISPLAY_FIELD_MODE;
    r.Width = 640;
    r.Height = 480;
    for (int invalid : {-1, 0, 8, 17})
    {
        r.Bpp = invalid;
        EXPECT_EQ(display->ApplyDisplay(&r, nullptr), BP_ERROR_OUT_OF_RANGE);
    }
    service.DrainPendingActions();
    EXPECT_EQ(runtime.displayTransitionCount, 0);
    EXPECT_EQ(runtime.persistentConfig.bpp, 32);

    r.Width = 1920;
    r.Height = 1080;
    r.Bpp = 16;
    BP_DisplayApplyResult result{};
    result.StructSize = sizeof(result);
    ASSERT_EQ(display->ApplyDisplay(&r, &result), BP_OK);
    EXPECT_FALSE(result.RestartRequired);
    service.DrainPendingActions();
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.Bpp, 32);
    EXPECT_EQ(state.NativeScreenMode, 5);
    EXPECT_EQ(runtime.persistentConfig.bpp, 16);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), state.NativeScreenMode);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ), 5);
    PlayerDisplayModeEntry startup{};
    ASSERT_TRUE(runtime.ResolveMode(runtime.persistentConfig, 0, startup));
    EXPECT_EQ(startup.bpp, state.Bpp);
    EXPECT_EQ(startup.nativeModeIndex, state.NativeScreenMode);
    bp_uint32_t index = 0;
    ASSERT_EQ(config->FindSetting("Graphics", "BitsPerPixel", &index), BP_OK);
    BP_SettingState depth{};
    depth.StructSize = sizeof(depth);
    ASSERT_EQ(config->GetSettingState(index, &depth), BP_OK);
    EXPECT_EQ(depth.RuntimeValue.Data.IntValue, 32);
    EXPECT_EQ(depth.PersistentValue.Data.IntValue, 16);
    EXPECT_FALSE(depth.StateFlags & BP_SETTING_STATE_RESTART_PENDING);
}

TEST_F(HostApiTest, UserFullscreenPreservesCustomWindowAcrossSaveAndRestart)
{
    runtime.persistentConfig.widescreen = runtime.runtimeConfig.widescreen = true;
    BP_DisplayApplyRequest r{};
    r.StructSize = sizeof(r);
    r.FieldMask = BP_DISPLAY_FIELD_MODE;
    r.Width = 813;
    r.Height = 507;
    r.Bpp = 32;
    ASSERT_EQ(display->ApplyDisplay(&r, nullptr), BP_OK);
    service.DrainPendingActions();
    ASSERT_EQ(runtime.runtimeConfig.width, 813);

    // Shared by Alt+Enter and TT_PLAYER_COMMAND_GO_FULLSCREEN.
    ASSERT_TRUE(service.SetUserFullscreen(true));
    ASSERT_TRUE(service.SetUserFullscreen(true));
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_TRUE(state.RenderFullScreen);
    EXPECT_FALSE(state.FullScreen);
    EXPECT_EQ(state.Width, 1920);
    EXPECT_EQ(state.Height, 1080);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), 5);

    ASSERT_EQ(config->Save(), BP_OK);
    CGameConfig disk;
    disk.LoadFromIni(iniPath.CStr());
    EXPECT_FALSE(disk.fullscreen);
    EXPECT_EQ(disk.width, 813);
    EXPECT_EQ(disk.height, 507);
    PlayerDisplayModeEntry next{};
    ASSERT_TRUE(runtime.ResolveMode(disk, 0, next));
    EXPECT_EQ(next.width, 813);
    EXPECT_EQ(next.height, 507);

    ASSERT_TRUE(service.SetUserFullscreen(false));
    EXPECT_FALSE(runtime.renderFullscreen);
    EXPECT_EQ(runtime.runtimeConfig.width, 813);
    EXPECT_EQ(runtime.runtimeConfig.height, 507);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), -1);

    // Leaving via the display service restores the same logical size.
    ASSERT_TRUE(service.SetUserFullscreen(true));
    r.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    r.FullScreen = 0;
    ASSERT_EQ(display->ApplyDisplay(&r, nullptr), BP_OK);
    service.DrainPendingActions();
    EXPECT_FALSE(runtime.renderFullscreen);
    EXPECT_EQ(runtime.runtimeConfig.width, 813);
    EXPECT_EQ(runtime.runtimeConfig.height, 507);

    // An explicit in-game mode choice supersedes the return size.
    ASSERT_TRUE(service.SetUserFullscreen(true));
    runtime.runtimeConfig.width = 640;
    runtime.runtimeConfig.height = 480;
    runtime.runtimeConfig.screenMode = 3;
    service.CommitWindowMode();
    ASSERT_TRUE(service.SetUserFullscreen(false));
    EXPECT_EQ(runtime.runtimeConfig.width, 640);
    EXPECT_EQ(runtime.persistentConfig.width, 640);
}

TEST_F(HostApiTest, UserFullscreenPersistsOnlyAfterSuccessfulNativeSwitch)
{
    runtime.failNextDisplayTransition = true;
    ASSERT_FALSE(service.SetUserFullscreen(true));
    EXPECT_FALSE(runtime.persistentConfig.fullscreen);
    EXPECT_FALSE(runtime.renderFullscreen);
    ASSERT_TRUE(service.SetUserFullscreen(true));
    EXPECT_TRUE(runtime.persistentConfig.fullscreen);
    EXPECT_TRUE(runtime.renderFullscreen);
    ASSERT_TRUE(service.SetUserFullscreen(false));
    EXPECT_FALSE(runtime.persistentConfig.fullscreen);
}

TEST_F(HostApiTest, SavedModeSupersedesPendingResizeWithoutEnteringInvalidFullscreen)
{
    runtime.persistentConfig.widescreen = runtime.runtimeConfig.widescreen = true;
    BP_DisplayApplyRequest r{};
    r.StructSize = sizeof(r);
    r.FieldMask = BP_DISPLAY_FIELD_MODE;
    r.Width = 813;
    r.Height = 507;
    r.Bpp = 32;
    ASSERT_EQ(display->ApplyDisplay(&r, nullptr), BP_OK);
    service.DrainPendingActions();
    ASSERT_EQ(runtime.runtimeConfig.width, 813);

    runtime.windowFocused = false;
    r.Width = 640;
    r.Height = 480;
    r.FieldMask |= BP_DISPLAY_FIELD_FULLSCREEN;
    r.FullScreen = 1;
    ASSERT_EQ(display->ApplyDisplay(&r, nullptr), BP_OK);
    service.DrainPendingActions();
    ASSERT_FALSE(runtime.renderFullscreen);

    // Only the fullscreen request survives this save-only change.
    r.ApplyFlags = BP_APPLY_NO_LIVE;
    r.Width = 1920;
    r.Height = 1080;
    r.FieldMask = BP_DISPLAY_FIELD_MODE;
    ASSERT_EQ(display->ApplyDisplay(&r, nullptr), BP_OK);
    runtime.windowFocused = true;
    service.DrainPendingActions();
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.LastApplyStatus, BP_ERROR_OUT_OF_RANGE);
    EXPECT_GT(state.LastApplyMessageLength, 0u);
    EXPECT_FALSE(state.TransitionPending);
    EXPECT_FALSE(state.RenderFullScreen);
    EXPECT_EQ(state.Width, 813);
    EXPECT_EQ(runtime.displayTransitionCount, 1);
    EXPECT_EQ(runtime.persistentConfig.width, 1920);
    PlayerDisplayModeEntry mode{};
    EXPECT_TRUE(runtime.ResolveMode(runtime.runtimeConfig, 0, mode));
    EXPECT_TRUE(runtime.ResolveMode(runtime.persistentConfig, 0, mode));
}

TEST_F(HostApiTest, ResizeWhileUnfocusedRevalidatesPendingFullscreen)
{
    runtime.persistentConfig.widescreen = runtime.runtimeConfig.widescreen = true;
    runtime.windowFocused = false;
    BP_DisplayApplyRequest r{};
    r.StructSize = sizeof(r);
    r.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    r.FullScreen = 1;
    ASSERT_EQ(display->ApplyDisplay(&r, nullptr), BP_OK);
    service.DrainPendingActions();
    service.WindowResized(813, 507);
    runtime.windowFocused = true;
    service.DrainPendingActions();
    service.DrainPendingActions();
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.LastApplyStatus, BP_ERROR_OUT_OF_RANGE);
    EXPECT_NE(XText(state.LastApplyMessage).Find("813x507"), XText::NPos);
    EXPECT_FALSE(state.TransitionPending);
    EXPECT_FALSE(state.RenderFullScreen);
    EXPECT_EQ(runtime.displayTransitionCount, 0);

    // A new valid request clears the diagnostic and resolves the latest native index.
    r.FieldMask |= BP_DISPLAY_FIELD_MODE;
    r.Width = 1920;
    r.Height = 1080;
    r.Bpp = 32;
    ASSERT_EQ(display->ApplyDisplay(&r, nullptr), BP_OK);
    runtime.drivers[0].modes.PopBack();
    service.DrainPendingActions();
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.LastApplyStatus, BP_OK);
    EXPECT_EQ(state.LastApplyMessageLength, 0u);
    EXPECT_EQ(state.NativeScreenMode, 4);
    EXPECT_TRUE(state.RenderFullScreen);
    EXPECT_EQ(runtime.displayTransitionCount, 1);
}

TEST_F(HostApiTest, GameModeKeepsValidPreferenceForDifferentRestartDriver)
{
    DriverMap &map = service.Drivers();
    map.Add(0, "sdlgpu", false);
    map.Add(1, "opengl", true);
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.ApplyFlags = BP_APPLY_NO_LIVE;
    request.FieldMask = BP_DISPLAY_FIELD_DRIVER | BP_DISPLAY_FIELD_MODE;
    request.Driver = 1;
    request.Width = 1280;
    request.Height = 720;
    request.Bpp = 32;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);

    // The game selects 640x480 at 60 Hz, available only on the live driver.
    runtime.runtimeConfig.screenMode = 2;
    service.CommitWindowMode();
    ASSERT_EQ(config->Save(), BP_OK);
    CGameConfig disk;
    disk.LoadFromIni(iniPath.CStr());
    EXPECT_EQ(map.Resolve(disk, -1), 1);
    EXPECT_EQ(disk.width, 1280);
    EXPECT_EQ(disk.height, 720);
    EXPECT_EQ(runtime.runtimeConfig.width, 640);
    PlayerDisplayModeEntry mode{};
    EXPECT_TRUE(runtime.ResolveMode(disk, 1, mode));
}

TEST_F(HostApiTest, FailedUserTogglePreservesPendingFullscreen)
{
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    request.FullScreen = 1;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    runtime.failNextDisplayTransition = true;
    ASSERT_FALSE(service.SetUserFullscreen(true));
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_TRUE(state.TransitionPending);
    EXPECT_EQ(state.LastApplyStatus, BP_ERROR_INTERNAL);
    service.DrainPendingActions();
    EXPECT_TRUE(runtime.renderFullscreen);
    EXPECT_EQ(runtime.displayTransitionCount, 2);
}

TEST_F(HostApiTest, GameModeSupersedesOnlyOlderModeRequests)
{
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_MODE;
    request.Width = 1920;
    request.Height = 1080;
    request.Bpp = 32;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    runtime.runtimeConfig.screenMode = 2;
    service.CommitWindowMode();
    service.DrainPendingActions();
    EXPECT_EQ(runtime.runtimeConfig.width, 640);
    EXPECT_EQ(runtime.persistentConfig.width, 640);
    EXPECT_EQ(runtime.displayTransitionCount, 0);

    const bp_uint64_t revision = service.ModeRevision();
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    service.CommitWindowMode(revision);
    service.DrainPendingActions();
    EXPECT_EQ(runtime.runtimeConfig.width, 1920);
    EXPECT_EQ(runtime.persistentConfig.width, 1920);
    EXPECT_EQ(runtime.displayTransitionCount, 1);
}

TEST_F(HostApiTest, NewerFullscreenRequestSurvivesUserToggleCallback)
{
    runtime.duringTransition = display;
    ASSERT_TRUE(service.SetUserFullscreen(true));
    EXPECT_TRUE(runtime.renderFullscreen);
    EXPECT_FALSE(runtime.persistentConfig.fullscreen);
    service.DrainPendingActions();
    EXPECT_FALSE(runtime.renderFullscreen);
}

TEST_F(HostApiTest, ResizeToNativeModeUpdatesCurrentIndexAndRefreshBeforeToggle)
{
    runtime.runtimeConfig.widescreen = true;
    service.WindowResized(1920, 1080);
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.NativeScreenMode, 5);
    EXPECT_EQ(state.RefreshRate, 144);
    ASSERT_TRUE(service.SetUserFullscreen(true));
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_TRUE(state.RenderFullScreen);
    EXPECT_EQ(state.Width, 1920);
    EXPECT_EQ(state.NativeScreenMode, 5);
    EXPECT_EQ(state.RefreshRate, 144);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), 5);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ), 5);
    EXPECT_EQ(runtime.persistentConfig.width, 640);
}

TEST_F(HostApiTest, ManualResizeCanToggleWithoutAllowingCustomConfig)
{
    ASSERT_FALSE(runtime.runtimeConfig.widescreen);
    service.WindowResized(813, 507);
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_MODE;
    request.Width = 813;
    request.Height = 507;
    request.Bpp = 32;
    EXPECT_EQ(display->ApplyDisplay(&request, nullptr), BP_ERROR_OUT_OF_RANGE);
    ASSERT_TRUE(service.SetUserFullscreen(true));
    EXPECT_TRUE(runtime.renderFullscreen);
    EXPECT_EQ(runtime.runtimeConfig.width, 1920);
    EXPECT_FALSE(runtime.persistentConfig.fullscreen);
    ASSERT_TRUE(service.SetUserFullscreen(false));
    EXPECT_EQ(runtime.runtimeConfig.width, 813);
    EXPECT_EQ(runtime.runtimeConfig.height, 507);
    EXPECT_FALSE(runtime.runtimeConfig.widescreen);
    EXPECT_EQ(runtime.persistentConfig.width, 640);
    EXPECT_EQ(display->ApplyDisplay(&request, nullptr), BP_ERROR_OUT_OF_RANGE);
}

TEST_F(HostApiTest, HiddenResizableWindowRestoresLogicalSizeWithDefaultSettings)
{
    ASSERT_TRUE(SDL_InitSubSystem(SDL_INIT_VIDEO)) << SDL_GetError();
    HostTestWindow window(SDL_CreateWindow("Player resize", 640, 480, SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE));
    ASSERT_TRUE(window.Get()) << SDL_GetError();
    ASSERT_FALSE(runtime.runtimeConfig.widescreen);
    runtime.window = window.Get();
    ASSERT_TRUE(SDL_SetWindowSize(window.Get(), 813, 507));
    ASSERT_TRUE(SDL_SyncWindow(window.Get()));
    int width, height;
    ASSERT_TRUE(SDL_GetWindowSize(window.Get(), &width, &height));
    ASSERT_EQ(width, 813);
    ASSERT_EQ(height, 507);
    service.WindowResized(width, height);
    ASSERT_TRUE(service.SetUserFullscreen(true));
    EXPECT_TRUE(runtime.renderFullscreen);
    EXPECT_EQ(runtime.displayTransitionCount, 1);

    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    request.FullScreen = 0;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    service.DrainPendingActions();
    EXPECT_FALSE(runtime.renderFullscreen);
    ASSERT_TRUE(SDL_GetWindowSize(window.Get(), &width, &height));
    EXPECT_EQ(width, 813);
    EXPECT_EQ(height, 507);
    EXPECT_EQ(runtime.runtimeConfig.width, width);
    EXPECT_EQ(runtime.runtimeConfig.height, height);
    runtime.window = nullptr;
}

TEST_F(HostApiTest, RemovedDesktopModeDoesNotTrapUserInFullscreen)
{
    runtime.runtimeConfig.widescreen = true;
    service.WindowResized(813, 507);
    ASSERT_TRUE(service.SetUserFullscreen(true));
    runtime.drivers[0].modes.Resize(4);
    ASSERT_TRUE(service.SetUserFullscreen(false));
    EXPECT_FALSE(runtime.renderFullscreen);
    EXPECT_EQ(runtime.runtimeConfig.width, 640);
    EXPECT_EQ(runtime.runtimeConfig.height, 480);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), 3);

    ASSERT_TRUE(service.SetUserFullscreen(true));
    runtime.drivers[0].modes.Clear();
    ASSERT_TRUE(service.SetUserFullscreen(false));
    EXPECT_FALSE(runtime.renderFullscreen);
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.NativeScreenMode, -1);
    EXPECT_EQ(state.RefreshRate, 0);
}

TEST_F(HostApiTest, SmallerDesktopRestoresFittingModeWithoutOverwritingPreferredSize)
{
    runtime.persistentConfig.widescreen = runtime.runtimeConfig.widescreen = true;
    runtime.drivers[0].modes.PushBack({6, 1280, 720, 32, 60});
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_MODE;
    request.Width = 1500;
    request.Height = 900;
    request.Bpp = 32;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    service.DrainPendingActions();
    ASSERT_TRUE(service.SetUserFullscreen(true));
    runtime.desktopWidth = 1280;
    runtime.desktopHeight = 720;
    ASSERT_TRUE(service.SetUserFullscreen(false));
    EXPECT_FALSE(runtime.renderFullscreen);
    EXPECT_EQ(runtime.runtimeConfig.width, 1280);
    EXPECT_EQ(runtime.runtimeConfig.height, 720);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), 6);
    ASSERT_EQ(config->Save(), BP_OK);
    CGameConfig disk;
    disk.LoadFromIni(iniPath.CStr());
    EXPECT_FALSE(disk.fullscreen);
    EXPECT_EQ(disk.width, 1500);
    EXPECT_EQ(disk.height, 900);
}

TEST_F(HostApiTest, FullscreenOnlyRebindsNativeIndexWhenModesAreReordered)
{
    runtime.windowFocused = false;
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    request.FullScreen = 1;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    service.DrainPendingActions();
    ASSERT_FALSE(runtime.renderFullscreen);

    XBuffer<PlayerDisplayModeEntry> &modes = runtime.drivers[0].modes;
    modes.Erase(modes.begin() + 3); // 640x480 at 75 Hz disappears.
    for (size_t i = 0; i < modes.Size(); ++i)
        modes[i].nativeModeIndex = static_cast<int>(i);
    runtime.windowFocused = true;
    service.DrainPendingActions();
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_TRUE(state.RenderFullScreen);
    EXPECT_EQ(state.NativeScreenMode, 2);
    EXPECT_EQ(state.RefreshRate, 60);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), 2);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ), 2);
}

TEST_F(HostApiTest, FullscreenOnlyUsesRevalidatedDepthWithoutChangingPreference)
{
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    request.FullScreen = 1;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    runtime.drivers[0].modes.Resize(2); // Only 8 and 16 bpp remain.
    service.DrainPendingActions();

    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_TRUE(state.RenderFullScreen);
    EXPECT_EQ(runtime.depthAtDispatch, 16);
    EXPECT_EQ(state.NativeScreenMode, 1);
    EXPECT_EQ(state.Bpp, 16);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), 1);
    EXPECT_EQ(runtime.persistentConfig.bpp, 32);
}

TEST_F(HostApiTest, FailedFullscreenDoesNotCommitRevalidatedDepth)
{
    runtime.drivers[0].modes.Resize(2);
    runtime.failNextDisplayTransition = true;
    ASSERT_FALSE(service.SetUserFullscreen(true));
    EXPECT_EQ(runtime.depthAtDispatch, 16);
    EXPECT_EQ(runtime.runtimeConfig.bpp, 32);
    EXPECT_EQ(runtime.runtimeConfig.screenMode, 3);
    EXPECT_FALSE(runtime.persistentConfig.fullscreen);
}

TEST_F(HostApiTest, DefaultManualWindowSurvivesRepeatedFullscreenToggles)
{
    service.WindowResized(813, 507);
    for (int i = 0; i < 3; ++i)
    {
        ASSERT_TRUE(service.SetUserFullscreen(true));
        ASSERT_TRUE(service.SetUserFullscreen(false));
        EXPECT_EQ(runtime.runtimeConfig.width, 813);
        EXPECT_EQ(runtime.runtimeConfig.height, 507);
        EXPECT_FALSE(runtime.persistentConfig.fullscreen);
        EXPECT_EQ(runtime.persistentConfig.width, 640);
        EXPECT_EQ(runtime.persistentConfig.height, 480);
    }
}

static void CheckFullscreen(const HostTestWindow &window, const MockHostRuntime &runtime, const BP_DisplayInterface *display,
                            const BP_ConfigInterface *config, bp_uint32_t widthIndex)
{
    int width, height;
    ASSERT_TRUE(ReadBorderlessSize(window.Get(), width, height));
    EXPECT_EQ(width, runtime.desktopWidth);
    EXPECT_EQ(height, runtime.desktopHeight);
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_TRUE(state.RenderFullScreen);
    EXPECT_EQ(state.Width, width);
    EXPECT_EQ(state.Height, height);
    EXPECT_EQ(state.NativeScreenMode, 4);
    EXPECT_EQ(state.RefreshRate, 60);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), 4);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ), 4);
    BP_SettingState setting{};
    setting.StructSize = sizeof(setting);
    ASSERT_EQ(config->GetSettingState(widthIndex, &setting), BP_OK);
    EXPECT_EQ(setting.RuntimeValue.Data.IntValue, width);
    EXPECT_EQ(setting.PersistentValue.Data.IntValue, 640);
}

TEST_F(HostApiTest, BorderlessFullscreenReportsSdlLogicalSizeAndRestoresWindow)
{
    // Use SDL's virtual display so CI executes an actual borderless switch
    // through the production helpers without taking over the user's desktop.
    ASSERT_TRUE(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE));
    ASSERT_TRUE(SDL_InitSubSystem(SDL_INIT_VIDEO)) << SDL_GetError();
    ASSERT_STREQ(SDL_GetCurrentVideoDriver(), "dummy");
    HostTestWindow window(SDL_CreateWindow("Borderless", 640, 480, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY));
    ASSERT_TRUE(window.Get()) << SDL_GetError();
    runtime.window = window.Get();
    runtime.useBorderlessWindow = true;
    const SDL_DisplayMode *desktop = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(window.Get()));
    ASSERT_NE(desktop, nullptr);
    runtime.desktopWidth = desktop->w;
    runtime.desktopHeight = desktop->h;
    ASSERT_TRUE(desktop->w != 640 || desktop->h != 480);
    runtime.drivers[0].modes.Resize(4);
    runtime.drivers[0].modes.PushBack({4, desktop->w, desktop->h, 32, 60});
    bp_uint32_t widthIndex;
    ASSERT_EQ(config->FindSetting("Graphics", "Width", &widthIndex), BP_OK);

    // Startup and focus changes use direct notifications outside the
    // deferred action queue. Neither should rewrite the return size.
    ASSERT_TRUE(ApplyBorderlessFullscreen(window.Get(), true));
    runtime.renderFullscreen = runtime.runtimeConfig.fullscreen = true;
    service.CaptureStartupConfig(runtime.runtimeConfig);
    CheckFullscreen(window, runtime, display, config, widthIndex);
    BP_SettingState startup{};
    startup.StructSize = sizeof(startup);
    ASSERT_EQ(config->GetSettingState(widthIndex, &startup), BP_OK);
    EXPECT_EQ(startup.StartupValue.Data.IntValue, runtime.desktopWidth);
    ASSERT_TRUE(ApplyBorderlessFullscreen(window.Get(), false));
    runtime.renderFullscreen = runtime.runtimeConfig.fullscreen = false;
    service.NotifyDisplayChanged(false);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), 3);

    ASSERT_TRUE(service.SetUserFullscreen(true));
    CheckFullscreen(window, runtime, display, config, widthIndex);
    // Repeated resize notifications must neither change the revision nor
    // turn the desktop pixels into a saved window size.
    bp_uint64_t before, after;
    ASSERT_EQ(display->GetRevision(&before), BP_OK);
    service.WindowResized(runtime.desktopWidth, runtime.desktopHeight);
    ASSERT_EQ(display->GetRevision(&after), BP_OK);
    EXPECT_EQ(before, after);
    ASSERT_EQ(config->Save(), BP_OK);
    CGameConfig disk;
    disk.LoadFromIni(iniPath.CStr());
    EXPECT_EQ(disk.width, 640);
    EXPECT_EQ(disk.height, 480);
    EXPECT_TRUE(disk.fullscreen);
    ASSERT_TRUE(service.SetUserFullscreen(false));
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    request.FullScreen = 1;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    service.DrainPendingActions();
    CheckFullscreen(window, runtime, display, config, widthIndex);
    request.FullScreen = 0;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    service.DrainPendingActions();
    int width, height;
    ASSERT_TRUE(SDL_GetWindowSize(window.Get(), &width, &height));
    EXPECT_EQ(width, 640);
    EXPECT_EQ(height, 480);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), 3);
    EXPECT_EQ(runtime.persistentConfig.width, 640);
    runtime.window = nullptr;
}

#include "HostProcessCases.h"
#include "HostPersistenceCases.h"
