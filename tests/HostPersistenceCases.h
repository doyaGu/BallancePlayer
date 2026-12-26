// Included by HostApiTest.cpp on both targets.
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

TEST_F(HostApiTest, CurrentModeTracksPreviewAndRefreshGroup)
{
    runtime.runtimeConfig.screenMode = 2; // 640x480 at 60 Hz, below the group maximum.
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
