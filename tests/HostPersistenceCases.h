// Included by HostApiTest.cpp on both targets.
static void ChangeIni(const std::string &path, const char *section, const char *key, const char *value)
{
    const auto stamp = fs::last_write_time(path);
    ASSERT_TRUE(WritePrivateProfileStringA(section, key, value, path.c_str()));
    fs::last_write_time(path, stamp + std::chrono::seconds(2));
}

static BP_DisplayApplyRequest FullHdMode()
{
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_MODE;
    request.Width = 1920;
    request.Height = 1080;
    request.Bpp = 32;
    return request;
}

TEST_F(HostApiTest, ShutdownRejectsInvalidMergeAfterMenuModeChange)
{
    ASSERT_GE(runtime.FindScreenMode(640, 480, 16, 0), 0);
    ASSERT_GE(runtime.FindScreenMode(1920, 1080, 32, 0), 0);
    // The game menu updates the saved mode in memory before the next INI flush.
    runtime.persistentConfig.width = 1920;
    runtime.persistentConfig.height = 1080;
    ChangeIni(iniPath, "Graphics", "BitsPerPixel", "16");
    const auto stamp = fs::last_write_time(iniPath);
    EXPECT_EQ(service.BeginShutdown(true), BP_ERROR_OUT_OF_RANGE);
    EXPECT_TRUE(service.IsShuttingDown());
    EXPECT_EQ(fs::last_write_time(iniPath), stamp);
    CGameConfig disk;
    disk.LoadFromIni(iniPath.c_str());
    EXPECT_EQ(disk.width, 640);
    EXPECT_EQ(disk.height, 480);
    EXPECT_EQ(disk.bpp, 16);
    EXPECT_EQ(runtime.persistentConfig.bpp, 32);
}

TEST_F(HostApiTest, HostSaveRejectsInvalidMergeAfterMenuModeChange)
{
    runtime.persistentConfig.width = 1920;
    runtime.persistentConfig.height = 1080;
    ChangeIni(iniPath, "Graphics", "BitsPerPixel", "16");
    EXPECT_EQ(config->Save(), BP_ERROR_OUT_OF_RANGE);
    CGameConfig disk;
    disk.LoadFromIni(iniPath.c_str());
    EXPECT_EQ(disk.width, 640);
    EXPECT_EQ(disk.height, 480);
    EXPECT_EQ(disk.bpp, 16);
    EXPECT_EQ(runtime.persistentConfig.width, 1920);
    EXPECT_EQ(runtime.persistentConfig.bpp, 32);
}

TEST_F(HostApiTest, MergedDriverResolvesItsOwnModeIndex)
{
    ChangeIni(iniPath, "Graphics", "Driver", "1");
    auto request = FullHdMode();
    request.FieldMask |= BP_DISPLAY_FIELD_FULLSCREEN;
    request.FullScreen = 1;
    BP_DisplayApplyResult result{};
    result.StructSize = sizeof(result);
    ASSERT_EQ(display->ApplyDisplay(&request, &result), BP_OK);
    EXPECT_EQ(result.ResolvedNativeModeIndex, 1);
    service.DrainPendingActions();
    EXPECT_EQ(runtime.runtimeConfig.driver, 1);
    EXPECT_EQ(runtime.runtimeConfig.screenMode, 1);
    EXPECT_EQ(runtime.persistentConfig.driver, 1);
}

TEST_F(HostApiTest, CorrectedExternalEditAllowsRetry)
{
    auto request = FullHdMode();
    ChangeIni(iniPath, "Graphics", "BitsPerPixel", "16");
    EXPECT_EQ(display->ApplyDisplay(&request, nullptr), BP_ERROR_OUT_OF_RANGE);
    ChangeIni(iniPath, "Graphics", "BitsPerPixel", "32");
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    service.DrainPendingActions();
    EXPECT_EQ(runtime.runtimeConfig.width, 1920);
    EXPECT_EQ(runtime.runtimeConfig.bpp, 32);
}

TEST_F(HostApiTest, DisplayRejectsUnsupportedMergedModeBeforeWriting)
{
    auto request = FullHdMode();
    ASSERT_GE(runtime.FindScreenMode(640, 480, 16, 0), 0);
    ASSERT_GE(runtime.FindScreenMode(1920, 1080, 32, 0), 0);
    ChangeIni(iniPath, "Graphics", "BitsPerPixel", "16");
    const auto stamp = fs::last_write_time(iniPath);
    BP_DisplayApplyResult result{};
    result.StructSize = sizeof(result);
    ASSERT_EQ(display->GetRevision(&request.ExpectedRevision), BP_OK);
    request.ApplyFlags = BP_APPLY_VALIDATE_ONLY;
    EXPECT_EQ(display->ApplyDisplay(&request, &result), BP_ERROR_OUT_OF_RANGE);
    request.ApplyFlags = 0;
    EXPECT_EQ(display->ApplyDisplay(&request, &result), BP_ERROR_OUT_OF_RANGE);
    EXPECT_FALSE(result.SavedToDisk);
    EXPECT_FALSE(result.Deferred);
    EXPECT_EQ(fs::last_write_time(iniPath), stamp);
    CGameConfig disk;
    disk.LoadFromIni(iniPath.c_str());
    EXPECT_EQ(disk.width, 640);
    EXPECT_EQ(disk.height, 480);
    EXPECT_EQ(disk.bpp, 16);
    EXPECT_EQ(runtime.persistentConfig.bpp, 32);
    bp_uint64_t revision;
    ASSERT_EQ(display->GetRevision(&revision), BP_OK);
    EXPECT_EQ(revision, request.ExpectedRevision);
    service.DrainPendingActions();
    EXPECT_EQ(runtime.displayTransitionCount, 0);
}

TEST_F(HostApiTest, ConfigRejectsUnsupportedMergedModeAndKeepsPendingAction)
{
    auto pending = FullHdMode();
    pending.ApplyFlags = BP_APPLY_NO_PERSIST;
    pending.Width = 640;
    pending.Height = 480;
    pending.Bpp = 16;
    ASSERT_EQ(display->ApplyDisplay(&pending, nullptr), BP_OK);
    ChangeIni(iniPath, "Graphics", "BitsPerPixel", "16");
    BP_ConfigRevisions revisions{};
    revisions.StructSize = sizeof(revisions);
    ASSERT_EQ(config->GetRevisions(&revisions), BP_OK);
    BP_ConfigEdit edits[2]{};
    for (auto &edit : edits)
    {
        edit.StructSize = sizeof(edit);
        edit.Section = "Graphics";
    }
    edits[0].Key = "Width";
    edits[0].NewValue = MakeInt(1920);
    edits[1].Key = "Height";
    edits[1].NewValue = MakeInt(1080);
    BP_ConfigApplyRequest request{};
    request.StructSize = sizeof(request);
    request.Edits = edits;
    request.EditCount = 2;
    request.ExpectedValueRevision = revisions.ValueRevision;
    BP_ConfigApplyResult result{};
    result.StructSize = sizeof(result);
    request.Flags = BP_APPLY_VALIDATE_ONLY;
    EXPECT_EQ(config->ApplyEdits(&request, &result), BP_ERROR_OUT_OF_RANGE);
    request.Flags = 0;
    EXPECT_EQ(config->ApplyEdits(&request, &result), BP_ERROR_OUT_OF_RANGE);
    EXPECT_FALSE(result.SavedToDisk);
    ASSERT_EQ(config->GetRevisions(&revisions), BP_OK);
    EXPECT_EQ(revisions.ValueRevision, request.ExpectedValueRevision);
    EXPECT_EQ(runtime.persistentConfig.width, 640);
    EXPECT_EQ(runtime.persistentConfig.bpp, 32);
    CGameConfig disk;
    disk.LoadFromIni(iniPath.c_str());
    EXPECT_EQ(disk.width, 640);
    EXPECT_EQ(disk.height, 480);
    EXPECT_EQ(disk.bpp, 16);
    service.DrainPendingActions();
    EXPECT_EQ(runtime.runtimeConfig.bpp, 16);
    EXPECT_EQ(runtime.displayTransitionCount, 1);
}

TEST_F(HostApiTest, UnrelatedExternalEditSurvivesModeChange)
{
    ChangeIni(iniPath, "Startup", "Verbose", "1");
    auto request = FullHdMode();
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    service.DrainPendingActions();
    EXPECT_EQ(runtime.runtimeConfig.width, 1920);
    EXPECT_TRUE(runtime.persistentConfig.verbose);
    EXPECT_EQ(GetPrivateProfileIntA("Startup", "Verbose", 0, iniPath.c_str()), 1u);
}

TEST_F(HostApiTest, AppliedModeClearsCliOverrideDespiteFullscreenFailure)
{
    bool flags[CGameConfig::eFieldCount]{};
    CmdlineParser parser("--bpp=16");
    playeroptions::ApplyConfigOptions(runtime.runtimeConfig, parser, flags, CGameConfig::eFieldCount);
    runtime.runtimeConfig.screenMode = 1;
    service.Attach(&runtime, flags, CGameConfig::eFieldCount);
    bp_uint32_t index;
    ASSERT_EQ(config->FindSetting("Graphics", "BitsPerPixel", &index), BP_OK);
    BP_SettingState setting{};
    setting.StructSize = sizeof(setting);
    ASSERT_EQ(config->GetSettingState(index, &setting), BP_OK);
    ASSERT_TRUE(setting.StateFlags & BP_SETTING_STATE_CLI_OVERRIDDEN);

    auto request = FullHdMode();
    request.FieldMask |= BP_DISPLAY_FIELD_FULLSCREEN;
    request.FullScreen = 1;
    request.ApplyFlags = BP_APPLY_NO_PERSIST;
    runtime.failNextFullscreen = true;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    service.DrainPendingActions();

    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.LastApplyStatus, BP_ERROR_INTERNAL);
    EXPECT_FALSE(state.RenderFullScreen);
    EXPECT_EQ(state.Width, 1920);
    EXPECT_EQ(state.Bpp, 32);
    EXPECT_EQ(runtime.persistentConfig.width, 640);
    ASSERT_EQ(config->GetSettingState(index, &setting), BP_OK);
    EXPECT_FALSE(setting.StateFlags & BP_SETTING_STATE_CLI_OVERRIDDEN);
}

TEST_F(HostApiTest, FailedModePreviewKeepsCliOverrideUntilSuccess)
{
    bool flags[CGameConfig::eFieldCount]{};
    CmdlineParser parser("--bpp=16");
    playeroptions::ApplyConfigOptions(runtime.runtimeConfig, parser, flags, CGameConfig::eFieldCount);
    service.Attach(&runtime, flags, CGameConfig::eFieldCount);
    bp_uint32_t index;
    ASSERT_EQ(config->FindSetting("Graphics", "BitsPerPixel", &index), BP_OK);
    BP_SettingState state{};
    state.StructSize = sizeof(state);
    auto request = FullHdMode();
    request.ApplyFlags = BP_APPLY_NO_PERSIST;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    ASSERT_EQ(config->GetSettingState(index, &state), BP_OK);
    EXPECT_TRUE(state.StateFlags & BP_SETTING_STATE_CLI_OVERRIDDEN);
    const auto modes = runtime.drivers[0].modes;
    runtime.drivers[0].modes.resize(4);
    service.DrainPendingActions();
    ASSERT_EQ(config->GetSettingState(index, &state), BP_OK);
    EXPECT_EQ(state.RuntimeValue.Data.IntValue, 16);
    EXPECT_TRUE(state.StateFlags & BP_SETTING_STATE_CLI_OVERRIDDEN);
    runtime.drivers[0].modes = modes;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    runtime.failNextDisplayTransition = true;
    service.DrainPendingActions();
    ASSERT_EQ(config->GetSettingState(index, &state), BP_OK);
    EXPECT_TRUE(state.StateFlags & BP_SETTING_STATE_CLI_OVERRIDDEN);

    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    auto saved = request;
    saved.ApplyFlags = BP_APPLY_NO_LIVE;
    ASSERT_EQ(display->ApplyDisplay(&saved, nullptr), BP_OK);
    service.DrainPendingActions();
    ASSERT_EQ(config->GetSettingState(index, &state), BP_OK);
    EXPECT_EQ(state.RuntimeValue.Data.IntValue, 16);
    EXPECT_TRUE(state.StateFlags & BP_SETTING_STATE_CLI_OVERRIDDEN);

    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    service.DrainPendingActions();
    ASSERT_EQ(config->GetSettingState(index, &state), BP_OK);
    EXPECT_EQ(state.RuntimeValue.Data.IntValue, 32);
    EXPECT_FALSE(state.StateFlags & BP_SETTING_STATE_CLI_OVERRIDDEN);
}

TEST_F(HostApiTest, SaveTracksExternalChangesAndRejectsStaleRequests)
{
    BP_ConfigRevisions revisions{};
    revisions.StructSize = sizeof(revisions);
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(config->GetRevisions(&revisions), BP_OK);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    const auto oldConfig = revisions.ValueRevision;
    const auto oldDisplay = state.Revision;
    ASSERT_FALSE(state.FullScreen);
    ChangeIni(iniPath, "Graphics", "FullScreen", "1");
    ASSERT_EQ(config->Save(), BP_OK);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    ASSERT_TRUE(state.FullScreen);
    ASSERT_EQ(config->GetRevisions(&revisions), BP_OK);
    EXPECT_GT(revisions.ValueRevision, oldConfig);
    EXPECT_GT(state.Revision, oldDisplay);

    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.ExpectedRevision = oldDisplay;
    request.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    EXPECT_EQ(display->ApplyDisplay(&request, nullptr), BP_ERROR_CONFLICT);
    EXPECT_EQ(GetPrivateProfileIntA("Graphics", "FullScreen", 0, iniPath.c_str()), 1u);

    const auto saved = revisions.ValueRevision;
    ASSERT_EQ(config->Save(), BP_OK);
    ASSERT_EQ(config->GetRevisions(&revisions), BP_OK);
    EXPECT_EQ(revisions.ValueRevision, saved);
    ChangeIni(iniPath, "Startup", "Verbose", "1");
    ASSERT_EQ(config->Save(), BP_OK);
    ASSERT_EQ(config->GetRevisions(&revisions), BP_OK);
    EXPECT_GT(revisions.ValueRevision, saved);
    bp_uint64_t displayRevision;
    ASSERT_EQ(display->GetRevision(&displayRevision), BP_OK);
    EXPECT_EQ(displayRevision, state.Revision);
}

TEST_F(HostApiTest, ExternalSaveSupersedesPendingFullscreen)
{
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    request.FullScreen = 1;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    ChangeIni(iniPath, "Graphics", "FullScreen", "0");
    ASSERT_EQ(config->Save(), BP_OK);
    ASSERT_FALSE(runtime.persistentConfig.fullscreen);
    service.DrainPendingActions();
    EXPECT_FALSE(runtime.runtimeConfig.fullscreen);
    EXPECT_EQ(runtime.displayTransitionCount, 0);
}

TEST_F(HostApiTest, UnrelatedEditMergesExternalFullscreenAndKeepsPendingMode)
{
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_MODE | BP_DISPLAY_FIELD_FULLSCREEN;
    request.Width = 1920;
    request.Height = 1080;
    request.Bpp = 32;
    request.FullScreen = 1;
    BP_DisplayApplyResult result{};
    result.StructSize = sizeof(result);
    ASSERT_EQ(display->ApplyDisplay(&request, &result), BP_OK);
    ChangeIni(iniPath, "Graphics", "FullScreen", "0");

    BP_ConfigEdit edit{};
    edit.StructSize = sizeof(edit);
    edit.Section = "Startup";
    edit.Key = "Verbose";
    edit.NewValue = MakeBool(true);
    BP_ConfigApplyRequest change{};
    change.StructSize = sizeof(change);
    change.Edits = &edit;
    change.EditCount = 1;
    ASSERT_EQ(config->ApplyEdits(&change, nullptr), BP_OK);
    bp_uint64_t revision;
    ASSERT_EQ(display->GetRevision(&revision), BP_OK);
    EXPECT_GT(revision, result.NewDisplayRevision);
    service.DrainPendingActions();
    EXPECT_EQ(runtime.runtimeConfig.width, 1920);
    EXPECT_FALSE(runtime.renderFullscreen);
}

TEST_F(HostApiTest, LivePreviewSurvivesDrainWithoutPersistingCoordinates)
{
    const int original = runtime.persistentConfig.posX;
    BP_ConfigEdit edits[2]{};
    for (auto &edit : edits)
    {
        edit.StructSize = sizeof(edit);
        edit.Section = "Window";
        edit.NewValue = MakeInt(-703);
    }
    edits[0].Key = "X";
    edits[1].Key = "Y";
    BP_ConfigApplyRequest request{};
    request.StructSize = sizeof(request);
    request.Edits = edits;
    request.EditCount = 2;
    request.Flags = BP_APPLY_NO_PERSIST;
    BP_ConfigApplyResult result{};
    result.StructSize = sizeof(result);
    ASSERT_EQ(config->ApplyEdits(&request, &result), BP_OK);
    EXPECT_FALSE(result.SavedToDisk);
    service.DrainPendingActions();
    EXPECT_EQ(runtime.runtimeConfig.posX, -703);
    EXPECT_EQ(runtime.persistentConfig.posX, original);
    CGameConfig disk;
    disk.LoadFromIni(iniPath.c_str());
    EXPECT_EQ(disk.posX, original);
    ASSERT_EQ(config->Save(), BP_OK);
    disk.LoadFromIni(iniPath.c_str());
    EXPECT_EQ(disk.posX, original);
}

TEST_F(HostApiTest, UnrelatedSaveDoesNotCommitFullscreenPreview)
{
    BP_DisplayApplyRequest preview{};
    preview.StructSize = sizeof(preview);
    preview.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    preview.FullScreen = 1;
    preview.ApplyFlags = BP_APPLY_NO_PERSIST;
    BP_DisplayApplyResult result{};
    result.StructSize = sizeof(result);
    ASSERT_EQ(display->ApplyDisplay(&preview, &result), BP_OK);
    service.DrainPendingActions();
    EXPECT_TRUE(runtime.renderFullscreen);
    EXPECT_FALSE(runtime.persistentConfig.fullscreen);
    BP_ConfigEdit edit{};
    edit.StructSize = sizeof(edit);
    edit.Section = "Startup";
    edit.Key = "Verbose";
    edit.NewValue = MakeBool(true);
    BP_ConfigApplyRequest request{};
    request.StructSize = sizeof(request);
    request.EditCount = 1;
    request.Edits = &edit;
    ASSERT_EQ(config->ApplyEdits(&request, nullptr), BP_OK);
    CGameConfig disk;
    disk.LoadFromIni(iniPath.c_str());
    EXPECT_TRUE(disk.verbose);
    EXPECT_FALSE(disk.fullscreen);
}

TEST_F(HostApiTest, SavedPositionSupersedesPendingMove)
{
    BP_ConfigEdit edits[2]{};
    for (auto &edit : edits)
    {
        edit.StructSize = sizeof(edit);
        edit.Section = "Window";
        edit.NewValue = MakeInt(-701);
    }
    edits[0].Key = "X";
    edits[1].Key = "Y";
    BP_ConfigApplyRequest request{};
    request.StructSize = sizeof(request);
    request.Edits = edits;
    request.EditCount = 2;
    ASSERT_EQ(config->ApplyEdits(&request, nullptr), BP_OK);
    request.Flags = BP_APPLY_NO_LIVE;
    edits[0].NewValue = MakeInt(-903);
    ASSERT_EQ(config->ApplyEdits(&request, nullptr), BP_OK);
    service.DrainPendingActions();
    CGameConfig disk;
    disk.LoadFromIni(iniPath.c_str());
    EXPECT_EQ(disk.posX, -903);
    EXPECT_EQ(runtime.persistentConfig.posX, -903);
    EXPECT_EQ(runtime.windowPosApplyCount, 0);
}

TEST_F(HostApiTest, PendingFullscreenIsSupersededOnlyByCommittedEdits)
{
    BP_DisplayApplyRequest displayEdit{};
    displayEdit.StructSize = sizeof(displayEdit);
    displayEdit.FieldMask = BP_DISPLAY_FIELD_FULLSCREEN;
    displayEdit.FullScreen = 1;
    ASSERT_EQ(display->ApplyDisplay(&displayEdit, nullptr), BP_OK);
    BP_ConfigEdit edit{};
    edit.StructSize = sizeof(edit);
    edit.Section = "Graphics";
    edit.Key = "FullScreen";
    edit.NewValue = MakeBool(false);
    BP_ConfigApplyRequest request{};
    request.StructSize = sizeof(request);
    request.Edits = &edit;
    request.EditCount = 1;
    request.Flags = BP_APPLY_VALIDATE_ONLY;
    ASSERT_EQ(config->ApplyEdits(&request, nullptr), BP_OK);
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_TRUE(state.TransitionPending);
    request.Flags = BP_APPLY_NO_LIVE;
    ASSERT_EQ(config->ApplyEdits(&request, nullptr), BP_OK);
    service.DrainPendingActions();
    EXPECT_FALSE(runtime.renderFullscreen);
    EXPECT_EQ(runtime.displayTransitionCount, 0);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_FALSE(state.TransitionPending);
}

TEST_F(HostApiTest, DisplayStateReportsLiveModeIndependentlyOfSavedMode)
{
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_MODE;
    request.Width = 1920;
    request.Height = 1080;
    request.Bpp = 32;
    const auto check = [&](int liveWidth, int liveHeight, int savedWidth) {
        BP_DisplayState state{};
        state.StructSize = sizeof(state);
        ASSERT_EQ(display->GetState(&state), BP_OK);
        EXPECT_EQ(state.Width, liveWidth);
        EXPECT_EQ(state.Height, liveHeight);
        EXPECT_EQ(state.Bpp, runtime.runtimeConfig.bpp);
        EXPECT_EQ(runtime.persistentConfig.width, savedWidth);
    };
    request.ApplyFlags = BP_APPLY_NO_PERSIST;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    service.DrainPendingActions();
    check(1920, 1080, 640);
    request.Width = 640;
    request.Height = 480;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    service.DrainPendingActions();
    check(640, 480, 640);

    request.Width = 1920;
    request.Height = 1080;
    request.ApplyFlags = BP_APPLY_NO_LIVE;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    service.DrainPendingActions();
    check(640, 480, 1920);

    request.ApplyFlags = BP_APPLY_NO_PERSIST;
    request.Width = 640;
    request.Height = 480;
    request.Bpp = 16;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    service.DrainPendingActions();
    check(640, 480, 1920);
    EXPECT_EQ(runtime.runtimeConfig.bpp, 16);
    EXPECT_EQ(runtime.persistentConfig.bpp, 32);
}

// Return the matching native index, and reject multiple current entries.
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

TEST_F(HostApiTest, MissingActiveModeClearsIndexAndRefreshRate)
{
    auto &modes = runtime.drivers[0].modes;
    modes.erase(modes.begin() + 2, modes.begin() + 4);
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.NativeScreenMode, -1);
    EXPECT_EQ(state.RefreshRate, 0);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), -1);
}

TEST_F(HostApiTest, ActiveModeFollowsReorderedListWhileTransitionIsDeferred)
{
    auto request = FullHdMode();
    request.FieldMask |= BP_DISPLAY_FIELD_FULLSCREEN;
    request.FullScreen = 1;
    Focus(false);
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    auto &modes = runtime.drivers[0].modes;
    std::swap(modes[5], modes[3]);
    modes[3].nativeModeIndex = 3;
    modes[5].nativeModeIndex = 5;
    service.DrainPendingActions();
    BP_DisplayState state{};
    state.StructSize = sizeof(state);
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_TRUE(state.TransitionPending);
    EXPECT_EQ(state.Width, 640);
    EXPECT_EQ(state.NativeScreenMode, 5);
    EXPECT_EQ(state.RefreshRate, 75);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), 5);
    Focus(true);
    service.DrainPendingActions();
    ASSERT_EQ(display->GetState(&state), BP_OK);
    EXPECT_EQ(state.Width, 1920);
    EXPECT_EQ(state.NativeScreenMode, 3);
    EXPECT_EQ(state.RefreshRate, 144);
}

TEST_F(HostApiTest, CurrentModeTracksPreviewAndRefreshGroup)
{
    runtime.runtimeConfig.screenMode = 2; // 640x480 at 60 Hz, below the group maximum.
    BP_DisplayState initial{};
    initial.StructSize = sizeof(initial);
    ASSERT_EQ(display->GetState(&initial), BP_OK);
    EXPECT_EQ(initial.NativeScreenMode, 2);
    EXPECT_EQ(initial.RefreshRate, 60);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), 2);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ), 3);
    BP_DisplayApplyRequest request{};
    request.StructSize = sizeof(request);
    request.FieldMask = BP_DISPLAY_FIELD_MODE;
    request.ApplyFlags = BP_APPLY_NO_PERSIST;
    request.Width = 1920;
    request.Height = 1080;
    request.Bpp = 32;
    ASSERT_EQ(display->ApplyDisplay(&request, nullptr), BP_OK);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), 2);
    service.DrainPendingActions();
    BP_DisplayState active{};
    active.StructSize = sizeof(active);
    ASSERT_EQ(display->GetState(&active), BP_OK);
    ASSERT_EQ(active.Width, 1920);
    EXPECT_EQ(runtime.persistentConfig.width, 640);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_ALL), active.NativeScreenMode);
    EXPECT_EQ(CurrentMode(display, 0, BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ), 5);
    EXPECT_EQ(CurrentMode(display, 1, BP_DISPLAY_MODE_FILTER_DEDUP_HIGHEST_HZ), -1);
}
