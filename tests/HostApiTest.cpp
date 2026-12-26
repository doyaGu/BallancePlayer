#include <chrono>
#include <gtest/gtest.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "CmdlineParser.h"
#include "HostApi.h"
#include "InstallerFixture.h"
#include "PlayerOptions.h"

namespace fs = std::filesystem;

namespace
{
    class MockHostRuntime : public IPlayerHostRuntime
    {
    public:
        struct MockDriver
        {
            std::string name;
            std::string desc;
            unsigned int flags = 1;
            std::vector<PlayerDisplayModeEntry> modes;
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
            drivers.push_back(d0);

            MockDriver d1;
            d1.name = "Secondary GPU";
            d1.desc = "Direct3D HAL 2";
            d1.modes = {
                { 0, 1280, 720, 32, 60 },
                { 1, 1920, 1080, 32, 120 },
            };
            drivers.push_back(d1);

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
        std::string GetExecutablePath() const override { return executablePath; }

        int GetDriverCount() const override { return static_cast<int>(drivers.size()); }

        bool GetDriverInfo(int driverIndex, std::string &outName, std::string &outDesc,
                           int &outRawModeCount, unsigned int &outFlags) const override
        {
            if (driverIndex < 0 || driverIndex >= static_cast<int>(drivers.size()))
                return false;
            outName = drivers[driverIndex].name;
            outDesc = drivers[driverIndex].desc;
            outRawModeCount = static_cast<int>(drivers[driverIndex].modes.size());
            outFlags = drivers[driverIndex].flags;
            return true;
        }

        bool GetRawDisplayModes(int driverIndex, std::vector<PlayerDisplayModeEntry> &outModes) const override
        {
            if (driverIndex < 0 || driverIndex >= static_cast<int>(drivers.size()))
                return false;
            outModes = drivers[driverIndex].modes;
            return true;
        }

        int FindScreenMode(int width, int height, int bpp, int driver) const override
        {
            if (driver < 0 || driver >= static_cast<int>(drivers.size()))
                return -1;
            int bestIndex = -1;
            int bestHz = -1;
            for (const auto &m : drivers[driver].modes)
            {
                if (m.width == width && m.height == height && m.bpp == bpp && m.refreshRate > bestHz)
                {
                    bestHz = m.refreshRate;
                    bestIndex = m.nativeModeIndex;
                }
            }
            return bestIndex;
        }

        void ApplyVerbose(bool verbose) override
        {
            ++verboseApplyCount;
            lastVerbose = verbose;
        }

        void PauseInput(bool paused) override
        {
            inputPauses.push_back(paused);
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

        bool ApplyDisplayTransition(bool changeMode, int driver, int screenMode,
                                    bool changeFullscreen, bool targetFullscreen,
                                    bool &modeApplied, std::string &outError) override
        {
            modeApplied = false;
            ++displayTransitionCount;
            if (failNextDisplayTransition)
            {
                failNextDisplayTransition = false;
                outError = "Simulated display device failure";
                return false;
            }
            if (changeMode && screenMode >= 0 && driver >= 0 && driver < static_cast<int>(drivers.size()))
            {
                for (const auto &m : drivers[driver].modes)
                {
                    if (m.nativeModeIndex == screenMode)
                    {
                        runtimeConfig.driver = driver;
                        runtimeConfig.screenMode = screenMode;
                        runtimeConfig.width = m.width;
                        runtimeConfig.height = m.height;
                        runtimeConfig.bpp = m.bpp;
                        modeApplied = true;
                        break;
                    }
                }
            }
            if (changeFullscreen)
            {
                if (failNextFullscreen)
                {
                    failNextFullscreen = false;
                    outError = "Simulated fullscreen failure";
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

        CGameConfig runtimeConfig;
        CGameConfig persistentConfig;
        std::vector<MockDriver> drivers;
        bool renderFullscreen = false;
        bool windowFocused = true;
        bool modalDialogOpen = false;
        bool restartSupported = true;
        bool restartScheduled = false;
        bool failNextDisplayTransition = false;
        bool failNextFullscreen = false;
        bp_uint32_t lastRestartFlags = 0;
        std::string executablePath = "C:\\Ballance\\Bin\\Player.exe";

        std::vector<bool> inputPauses;
        int verboseApplyCount = 0;
        bool lastVerbose = false;
        int clipCursorApplyCount = 0;
        bool lastClipCursor = false;
        int windowStyleApplyCount = 0;
        int windowPosApplyCount = 0;
        bool lastPosCenter = false;
        int displayTransitionCount = 0;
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
            tempDir = fs::temp_directory_path() / ("bp_host_api_test_" + std::to_string(::GetCurrentProcessId()) + "_" +
                                                   std::to_string(reinterpret_cast<uintptr_t>(this)));
            fs::create_directories(tempDir);
            iniPath = (tempDir / "Player.ini").string();
            runtime.runtimeConfig.SetPath(eConfigPath, iniPath.c_str());
            runtime.persistentConfig.SetPath(eConfigPath, iniPath.c_str());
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
            std::error_code ec;
            fs::remove_all(tempDir, ec);
        }

        void Focus(bool focused)
        {
            runtime.windowFocused = focused;
            service.UpdateInputFocus(focused);
        }

        void SetAlwaysHandleInput(bool enabled, bp_uint32_t flags)
        {
            BP_ConfigEdit edit{};
            edit.StructSize = sizeof(edit);
            edit.Section = "Window";
            edit.Key = "AlwaysHandleInput";
            edit.NewValue = MakeBool(enabled);
            BP_ConfigApplyRequest request{};
            request.StructSize = sizeof(request);
            request.Edits = &edit;
            request.EditCount = 1;
            request.Flags = flags;
            BP_ConfigApplyResult result{};
            result.StructSize = sizeof(result);
            ASSERT_EQ(config->ApplyEdits(&request, &result), BP_OK);
            EXPECT_EQ(result.AppliedLiveCount, (flags & (BP_APPLY_NO_LIVE | BP_APPLY_VALIDATE_ONLY)) ? 0u : 1u);
        }

        fs::path tempDir;
        std::string iniPath;
        MockHostRuntime runtime;
        PlayerHostService service;
        const BP_HostInterface *host = nullptr;
        const BP_ConfigInterface *config = nullptr;
        const BP_DisplayInterface *display = nullptr;
    };
} // namespace

TEST_F(HostApiTest, EntryPointValidationAndThreadCheck)
{
    const void *iface = nullptr;
    EXPECT_EQ(BP_GetHostInterface(nullptr, 1, &iface), BP_ERROR_INVALID_ARGUMENT);
    EXPECT_EQ(BP_GetHostInterface(BP_HOST_INTERFACE_ID, 1, nullptr), BP_ERROR_INVALID_ARGUMENT);
    EXPECT_EQ(BP_GetHostInterface("unknown.iface", 1, &iface), BP_ERROR_NOT_FOUND);
    EXPECT_EQ(BP_GetHostInterface(BP_HOST_INTERFACE_ID, 99, &iface), BP_ERROR_VERSION_MISMATCH);

    bp_int32_t bgResult = BP_OK;
    std::thread worker([&]() {
        const void *bgIface = nullptr;
        bgResult = BP_GetHostInterface(BP_HOST_INTERFACE_ID, 1, &bgIface);
    });
    worker.join();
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
    EXPECT_NE(info.Capabilities & BP_HOST_CAP_RESTART, 0u);
    EXPECT_EQ(info.MainThreadId, static_cast<bp_uint32_t>(::GetCurrentThreadId()));

    size_t reqLen = 0;
    EXPECT_EQ(host->GetPath(BP_PATH_CONFIG, nullptr, 10, &reqLen), BP_ERROR_INVALID_ARGUMENT);
    ASSERT_EQ(host->GetPath(BP_PATH_CONFIG, nullptr, 0, &reqLen), BP_OK);
    EXPECT_EQ(reqLen, iniPath.size());

    char tiny[4] = {};
    size_t reportedLen = 0;
    EXPECT_EQ(host->GetPath(BP_PATH_CONFIG, tiny, sizeof(tiny), &reportedLen), BP_ERROR_BUFFER_TOO_SMALL);
    EXPECT_EQ(reportedLen, iniPath.size());
    EXPECT_EQ(tiny[3], '\0');

    std::vector<char> fullBuf(reqLen + 1, '\0');
    ASSERT_EQ(host->GetPath(BP_PATH_CONFIG, fullBuf.data(), fullBuf.size(), &reportedLen), BP_OK);
    EXPECT_EQ(std::string(fullBuf.data()), iniPath);

    BP_RestartRequest req{};
    req.StructSize = sizeof(req);
    req.Flags = BP_RESTART_DROP_RUNTIME_CLI_ARGS;
    ASSERT_EQ(host->RequestRestart(&req), BP_OK);
    EXPECT_TRUE(runtime.restartScheduled);
    EXPECT_EQ(runtime.lastRestartFlags, BP_RESTART_DROP_RUNTIME_CLI_ARGS);
    EXPECT_EQ(host->RequestRestart(&req), BP_ERROR_BUSY);
}

TEST_F(HostApiTest, SchemaCoversAllSettingsAndChoices)
{
    bp_uint32_t catCount = 0;
    ASSERT_EQ(config->GetCategoryCount(&catCount), BP_OK);
    EXPECT_EQ(catCount, 4u);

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
    runtime.persistentConfig.verbose = true;
    ASSERT_EQ(service.BeginShutdown(true), BP_OK);
    EXPECT_EQ(GetPrivateProfileIntA("Startup", "Verbose", 0, iniPath.c_str()), 1u);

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
    verify.LoadFromIni(iniPath.c_str());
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

TEST_F(HostApiTest, DeferredModeIsResolvedAgainAfterFocusReturns)
{
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_MODE | BP_DISPLAY_FIELD_FULLSCREEN;
    request.Width = 1920;
    request.Height = 1080;
    request.Bpp = 32;
    request.FullScreen = 1;
    runtime.windowFocused = false;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    service.DrainPendingActions();
    ASSERT_EQ(runtime.displayTransitionCount, 0);

    auto &modes = runtime.drivers[0].modes;
    std::swap(modes[5], modes[3]);
    modes[3].nativeModeIndex = 3;
    modes[5].nativeModeIndex = 5;
    runtime.windowFocused = true;
    service.DrainPendingActions();
    EXPECT_EQ(runtime.runtimeConfig.width, 1920);
    EXPECT_EQ(runtime.runtimeConfig.screenMode, 3);
    EXPECT_TRUE(runtime.renderFullscreen);
}

TEST_F(HostApiTest, MissingDeferredModeRejectsTheWholeTransition)
{
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_MODE | BP_DISPLAY_FIELD_FULLSCREEN;
    request.Width = 1920;
    request.Height = 1080;
    request.Bpp = 32;
    request.FullScreen = 1;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    runtime.drivers[0].modes.resize(4);
    service.DrainPendingActions();
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(runtime.displayTransitionCount, 0);
    EXPECT_FALSE(state.TransitionPending);
    EXPECT_FALSE(state.RenderFullScreen);
    EXPECT_EQ(state.LastApplyStatus, BP_ERROR_OUT_OF_RANGE);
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
    EXPECT_EQ(res.Deferred, 1);

    // Entering fullscreen while unfocused stays deferred until focus returns
    runtime.windowFocused = false;
    BP_DisplayApplyRequest fsReq{};
    fsReq.StructSize = sizeof(fsReq);
    fsReq.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    fsReq.FullScreen = 1;
    ASSERT_EQ(display->ApplyDisplay(&fsReq, &res), BP_OK);
    EXPECT_FALSE(res.RestartRequired); // The driver and fullscreen are still queued together.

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

TEST_F(HostApiTest, InputValidationDoesNotResumePausedInput)
{
    Focus(false);
    SetAlwaysHandleInput(true, BP_APPLY_VALIDATE_ONLY);
    EXPECT_FALSE(runtime.runtimeConfig.alwaysHandleInput);
    EXPECT_FALSE(runtime.persistentConfig.alwaysHandleInput);
    EXPECT_EQ(runtime.inputPauses, std::vector<bool>({true}));
    Focus(true);
    EXPECT_EQ(runtime.inputPauses, std::vector<bool>({true, false}));
}

TEST_F(HostApiTest, UnfocusedInputPreviewResumesOnlyTheFocusPause)
{
    Focus(false);
    Focus(false);
    EXPECT_EQ(runtime.inputPauses, std::vector<bool>({true}));
    SetAlwaysHandleInput(true, BP_APPLY_NO_PERSIST);
    EXPECT_TRUE(runtime.runtimeConfig.alwaysHandleInput);
    EXPECT_FALSE(runtime.persistentConfig.alwaysHandleInput);
    EXPECT_EQ(runtime.inputPauses, std::vector<bool>({true, false}));
    Focus(true);
    Focus(false);
    Focus(true);
    EXPECT_EQ(runtime.inputPauses.size(), 2u);
}

TEST_F(HostApiTest, DisablingBackgroundInputPausesUntilFocusReturns)
{
    SetAlwaysHandleInput(true, 0);
    Focus(false);
    SetAlwaysHandleInput(false, BP_APPLY_NO_LIVE);
    EXPECT_TRUE(runtime.runtimeConfig.alwaysHandleInput);
    EXPECT_TRUE(runtime.inputPauses.empty());
    SetAlwaysHandleInput(false, 0);
    EXPECT_EQ(runtime.inputPauses, std::vector<bool>({true}));
    Focus(true);
    Focus(true);
    EXPECT_EQ(runtime.inputPauses, std::vector<bool>({true, false}));
}

TEST_F(HostApiTest, OnlyParsedValuesOverrideConfig)
{
    bool flags[CGameConfig::eFieldCount]{};
    CmdlineParser parser("--width --verbose --height=abc -x -42 --position-x=bad");
    playeroptions::ApplyConfigOptions(runtime.runtimeConfig, parser, flags, CGameConfig::eFieldCount);
    service.Attach(&runtime, flags, CGameConfig::eFieldCount);
    EXPECT_TRUE(flags[CGameConfig::eField_verbose]);
    EXPECT_TRUE(flags[CGameConfig::eField_posX]);
    EXPECT_EQ(runtime.runtimeConfig.posX, -42);
    for (const char *key : {"Width", "Height"})
    {
        bp_uint32_t index;
        ASSERT_EQ(config->FindSetting("Graphics", key, &index), BP_OK);
        BP_SettingState state{};
        state.StructSize = sizeof(state);
        ASSERT_EQ(config->GetSettingState(index, &state), BP_OK);
        EXPECT_FALSE(state.StateFlags & BP_SETTING_STATE_CLI_OVERRIDDEN) << key;
    }
}

TEST_F(HostApiTest, BuildPathOnlyCommandLinePreservesPathsDropsRuntimeFlags)
{
    const char *orig = "--config \"C:\\My Game\\Player.ini\" --fullscreen -w 1920 --root-path D:\\Ballance\\ -u";
    std::string rebuilt = playeroptions::BuildPathOnlyCommandLine(orig);
    EXPECT_EQ(rebuilt, "--config \"C:\\My Game\\Player.ini\" --root-path D:\\Ballance\\");
}

TEST(Installation, LocationAndPhysicalLockContinuity)
{
    auto base = fs::temp_directory_path()/("bp-lock-"+std::to_string(GetCurrentProcessId()));
    fs::create_directories(base/"a");
    fs::create_directories(base/"b");
    auto component=base/"shared/plugins";
    {
        PlayerInstall::Use read;
        read.Acquire((base/"a").string().c_str(), {component.string()});
        ASSERT_TRUE(read);
        ASSERT_FALSE(InstallerFixture::TryUse({component,base/"b"},true));
        ASSERT_FALSE(fs::exists(component));
        ASSERT_TRUE(InstallerFixture::TryUse({base/"b"},true));
    }
    fs::path marker;
    {
        auto install=InstallerFixture::TryUse({component,base/"a"},true);
        ASSERT_TRUE(install);
        ASSERT_TRUE(fs::is_directory(component));
        PlayerInstall::Use blocked;
        blocked.Acquire((base/"b").string().c_str(), {(component/".").string()});
        EXPECT_FALSE(blocked);
        marker=install.markers.back();
        std::ofstream(marker)<<"unfinished";
    }
    PlayerInstall::Use interrupted;
    EXPECT_THROW(interrupted.Acquire((base/"a").string().c_str(), {component.string()}), std::runtime_error);
    ASSERT_TRUE(InstallerFixture::TryUse({component,base/"a"},true,true));
    fs::remove_all(base);
}

TEST(Installation, Utf8ComponentsShareTheInstallerLease)
{
    const auto base = fs::temp_directory_path() / ("player-utf8-" +
                      std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const auto root = base / fs::u8path(u8"player-\u8def\u5f84-\U0001f3ae");
    const auto component = root / fs::u8path(u8"\u6a21\u5757") / "Shared";
    fs::create_directories(component);
    PlayerInstall::Use reader;
    const auto rootBytes = root.u8string();
    const auto componentBytes = component.u8string();
    reader.Acquire(std::string(rootBytes.begin(), rootBytes.end()).c_str(),
                   {std::string(componentBytes.begin(), componentBytes.end())}, true);
    ASSERT_TRUE(reader);
    EXPECT_EQ(fs::u8path(reader.gameRoot), fs::canonical(root));
    EXPECT_FALSE(InstallerFixture::TryUse({component}, true));
    reader.Release();
    EXPECT_TRUE(InstallerFixture::TryUse({component}, true));
    fs::remove_all(base);
}

TEST_F(HostApiTest, Lifecycle) {
    ASSERT_TRUE(BP_IFACE_HAS(host, BP_HostInterface, CompleteCleanup));
    auto &use = PlayerInstall::ActiveUse();
    auto dir = std::filesystem::temp_directory_path() / ("player-p3-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directory(dir);
    use.Acquire(dir.string().c_str(), {});
    ASSERT_TRUE(bool(use));
    int phase = 0;
    auto step = +[](void *d)->bp_int32_t {return ++*static_cast<int*>(d)==1?BP_ERROR_BUSY:BP_OK;};
    auto exit = +[](void *d){++*static_cast<int*>(d);PlayerLifecycle::Exit();};
    ASSERT_EQ(host->RegisterCleanup(&phase,step,exit),BP_OK);
    EXPECT_EQ(host->RegisterCleanup(&phase,step,exit),BP_ERROR_BUSY);
    EXPECT_FALSE(PlayerLifecycle::Ready());
    EXPECT_TRUE(PlayerLifecycle::Ready());
    PlayerLifecycle::Exit();PlayerLifecycle::Exit();
    EXPECT_EQ(phase,3);
    EXPECT_EQ(host->CompleteCleanup(nullptr),BP_ERROR_INVALID_ARGUMENT);
    EXPECT_EQ(host->CompleteCleanup(&phase),BP_OK);
    PlayerLifecycle::ReleaseInstallation(use);
    EXPECT_TRUE(bool(InstallerFixture::TryUse({dir},true)));
    std::filesystem::remove_all(dir);
}

static PlayerInstall::Use &TestInstallation() { return PlayerInstall::ActiveUse(); }
#include "HostProcessCases.h"
#include "HostPersistenceCases.h"

TEST_F(HostApiTest, WindowedDriverChangeUsesOnlyActiveModeIndices)
{
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_DRIVER | BP_DISPLAY_FIELD_MODE;
    request.Driver = 1;
    request.Width = 1920;
    request.Height = 1080;
    request.Bpp = 32;
    BP_DisplayApplyResult result{};
    result.StructSize = sizeof(result);
    ASSERT_EQ(display->ApplyDisplay(&request, &result), BP_OK);
    ASSERT_TRUE(result.RestartRequired);
    service.DrainPendingActions();

    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.Driver, 0);
    EXPECT_EQ(state.PersistentDriver, 1);
    EXPECT_EQ(state.Width, 1920);
    EXPECT_EQ(state.Height, 1080);
    EXPECT_EQ(state.Bpp, 32);
    EXPECT_EQ(state.NativeScreenMode, 5);
    EXPECT_EQ(state.RefreshRate, 144);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), 5);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ), 5);
    EXPECT_EQ(CurrentMode(display, 1, BP_DISPLAY_MODE_FILTER_ALL), -1);

    // The active device lacks this second choice. Keep the working mode
    // intact until the saved driver takes over on restart.
    request.Width = 1280;
    request.Height = 720;
    ASSERT_EQ(display->ApplyDisplay(&request, &result), BP_OK);
    ASSERT_TRUE(result.RestartRequired);
    service.DrainPendingActions();
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.NativeScreenMode, 5);
    EXPECT_EQ(state.Width, 1920);
    EXPECT_EQ(runtime.persistentConfig.width, 1280);
    EXPECT_EQ(runtime.runtimeConfig.driver, 0);
    EXPECT_EQ(runtime.displayTransitionCount, 1);
}

TEST_F(HostApiTest, SavedFullscreenDoesNotMakeWindowedDriverSwitchLive)
{
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    request.FullScreen = 1;
    request.ApplyFlags = BP_APPLY_NO_LIVE;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);

    request.FieldMask = BP_DISPLAY_FIELD_DRIVER | BP_DISPLAY_FIELD_MODE;
    request.Driver = 1;
    request.Width = 1280;
    request.Height = 720;
    request.Bpp = 32;
    request.ApplyFlags = BP_APPLY_DEFAULT;
    BP_DisplayApplyResult result{};
    result.StructSize = sizeof(result);
    ASSERT_EQ(display->ApplyDisplay(&request, &result), BP_OK);
    EXPECT_TRUE(result.RestartRequired);
    service.DrainPendingActions();
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_FALSE(state.RenderFullScreen);
    EXPECT_TRUE(state.FullScreen);
    EXPECT_EQ(state.Driver, 0);
    EXPECT_EQ(state.PersistentDriver, 1);
    BP_RestartState restart{};
    restart.StructSize = sizeof(restart);
    ASSERT_EQ(host->GetRestartState(&restart), BP_OK);
    EXPECT_EQ(restart.RestartRequired, result.RestartRequired);
}

TEST_F(HostApiTest, FullscreenOnlyCannotReplayAlreadyDrainedDriverSelection)
{
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_DRIVER | BP_DISPLAY_FIELD_MODE;
    request.Driver = 1;
    request.Width = 1280;
    request.Height = 720;
    request.Bpp = 32;
    BP_DisplayApplyResult result{};
    result.StructSize = sizeof(result);
    ASSERT_EQ(display->ApplyDisplay(&request, &result), BP_OK);
    ASSERT_TRUE(result.RestartRequired);
    service.DrainPendingActions();

    request.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    request.FullScreen = 1;
    ASSERT_EQ(display->ApplyDisplay(&request, &result), BP_OK);
    EXPECT_TRUE(result.RestartRequired);
    service.DrainPendingActions();
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_TRUE(state.RenderFullScreen);
    EXPECT_EQ(state.Driver, 0);
    EXPECT_EQ(state.PersistentDriver, 1);
    bp_uint32_t index;
    ASSERT_EQ(config->FindSetting("Graphics", "Driver", &index), BP_OK);
    BP_SettingState driver{};
    driver.StructSize = sizeof(driver);
    ASSERT_EQ(config->GetSettingState(index, &driver), BP_OK);
    EXPECT_TRUE(driver.StateFlags & BP_SETTING_STATE_RESTART_PENDING);

    // A new mode request while fullscreen can activate the saved driver.
    request.FieldMask = BP_DISPLAY_FIELD_DRIVER | BP_DISPLAY_FIELD_MODE;
    ASSERT_EQ(display->ApplyDisplay(&request, &result), BP_OK);
    EXPECT_FALSE(result.RestartRequired);
    service.DrainPendingActions();
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.Driver, 1);
    ASSERT_EQ(config->GetSettingState(index, &driver), BP_OK);
    EXPECT_FALSE(driver.StateFlags & BP_SETTING_STATE_RESTART_PENDING);
}

#include "CKAll.h"

TEST_F(HostApiTest, StartupAndResetExcludeBarrierWaitFromFirstGameFrame)
{
    ASSERT_EQ(CKStartUp(), CK_OK);
    struct Engine
    {
        CKContext *ctx = nullptr;
        ~Engine() { if (ctx) CKCloseContext(ctx); CKShutdown(); }
    } engine;
    ASSERT_EQ(CKCreateContext(&engine.ctx, nullptr, 0, CK_CONFIG_DISABLEDINPUT | CK_CONFIG_DISABLEDSOUND), CK_OK);
    auto ctx = engine.ctx;
    auto level = static_cast<CKLevel *>(ctx->CreateObject(CKCID_LEVEL));
    ASSERT_NE(level, nullptr);
    ctx->SetCurrentLevel(level);
    auto clock = ctx->GetTimeManager();
    auto &lease = TestInstallation();
    lease.Acquire(tempDir.string().c_str(), {});
    ASSERT_TRUE(lease);
    int remaining = 0;
    bool slow = false;
    struct Step { int &remaining; bool &slow; } startup{remaining, slow};
    auto step = +[](void *p) -> bp_int32_t {
        auto &s = *static_cast<Step *>(p);
        if (s.slow)
        {
            s.slow = false;
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
        }
        return s.remaining-- > 0 ? BP_ERROR_BUSY : BP_OK;
    };
    ASSERT_EQ(host->RegisterCleanup(&startup, step, +[](void *) {}), BP_OK);
    for (int delay : {0, 250, 500, 1000})
    {
        SCOPED_TRACE(delay);
        PlayerLifecycle::ResetForStartup(ctx);
        EXPECT_EQ(ctx->Play(), CK_OK);
        slow = delay == 250; // First callback completes without BUSY after Reset.
        remaining = delay > 250 ? 5 : 0;
        while (!PlayerLifecycle::Ready(clock))
        {
            EXPECT_FLOAT_EQ(clock->GetAbsoluteTime(), 0.0f);
            clock->ResetChronos(TRUE, TRUE);
            std::this_thread::sleep_for(std::chrono::milliseconds(delay / 5));
        }
        clock->ResetChronos(FALSE, TRUE);
        EXPECT_EQ(ctx->Process(), CK_OK);
        EXPECT_LT(clock->GetLastDeltaTimeFree(), 100.0f);
        EXPECT_LT(clock->GetAbsoluteTime(), 100.0f);
        // Subsequent normal polls must not reset the clock every frame.
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
        EXPECT_TRUE(PlayerLifecycle::Ready(clock));
        EXPECT_EQ(ctx->Process(), CK_OK);
        EXPECT_GE(clock->GetLastDeltaTimeFree(), 15.0f);
        ctx->Pause();
        remaining = 1;
        EXPECT_FALSE(PlayerLifecycle::Ready(clock));
        EXPECT_TRUE(PlayerLifecycle::Ready(clock));
        EXPECT_TRUE(clock->IsPaused());
    }
    EXPECT_EQ(host->CompleteCleanup(&startup), BP_OK);
    PlayerLifecycle::ReleaseInstallation(lease);
}
