// Included by HostApiTest.cpp. host_process.py coordinates real readers and writers.
// Each worker owns its own host singleton, CK shutdown state and OS locks.
static void WaitForInstaller(const HostTestPath &dir)
{
    std::ofstream(dir / "ready") << "ok";
    EXPECT_EQ(getchar(), 'x');
}

static bp_int32_t BP_CDECL AdvanceCleanup(void *data)
{
    return ++*static_cast<int *>(data) % 2 ? BP_ERROR_BUSY : BP_OK;
}

static void BP_CDECL CountCleanup(void *data)
{
    ++*static_cast<int *>(data);
}

TEST_F(HostApiTest, DISABLED_Process)
{
    ASSERT_NE(std::getenv("BP_CASE"), nullptr);
    ASSERT_NE(std::getenv("BP_SANDBOX"), nullptr);
    const XText mode = std::getenv("BP_CASE");
    const HostTestPath dir = std::getenv("BP_SANDBOX");
    PlayerInstallation &use = TestInstallation();
    const HostTestPath root = dir / "A";
    const HostTestPath shared = dir / "shared" / "Plugins";
    const HostTestPath mods = root / "ModLoader" / "Mods";
    const HostTestPath other = dir / "B";
    if (mode == "absent")
    {
        EXPECT_THROW(use.Acquire(XPathText(root).CStr(), {}), std::runtime_error);
        return;
    }
    if (mode == "parent")
    {
        use.Acquire(XPathText(root).CStr(), {XPathText((root / "ModLoader/Plugins"))});
        ASSERT_TRUE(use);
        WaitForInstaller(dir);
        return;
    }
    if (mode == "nested" || mode == "released")
    {
        InstallerFixture::Use writer = InstallerFixture::TryUse({other, root / "ModLoader/Plugins"}, true);
        EXPECT_EQ(bool(writer), mode == "released");
        if (mode == "nested")
            EXPECT_FALSE(InstallerFixture::TryUse({mods}, true));
        return;
    }
    if (mode == "alias-blocked" || mode == "alias-free")
    {
        InstallerFixture::Use writer = InstallerFixture::TryUse({other, dir / "linked"}, true);
        EXPECT_EQ(bool(writer), mode == "alias-free");
        return;
    }
    if (mode == "check")
    {
        EXPECT_FALSE(InstallerFixture::TryUse({shared / ".", other}, true));
        EXPECT_FALSE(InstallerFixture::TryUse({root}, true));
        EXPECT_FALSE(InstallerFixture::TryUse({mods}, true));
        EXPECT_TRUE(InstallerFixture::TryUse({other, shared}));
        EXPECT_TRUE(InstallerFixture::TryUse({other}, true));
        return;
    }
    if (mode == "free")
    {
        EXPECT_TRUE(InstallerFixture::TryUse({shared, root, mods}, true));
        return;
    }
    if (mode == "writer" || mode == "interrupt")
    {
        InstallerFixture::Use writer = InstallerFixture::TryUse({shared, other}, true);
        ASSERT_TRUE(writer);
        if (mode == "writer")
            WaitForInstaller(dir);
        else
            for (const HostTestPath &path : writer.markers)
                std::ofstream(path) << "pending";
        return;
    }
    if (mode == "busy")
    {
        use.Acquire(XPathText(root).CStr(), {XPathText(shared)});
        EXPECT_FALSE(use);
        return;
    }
    if (mode == "pending")
    {
        EXPECT_THROW(use.Acquire(XPathText(root).CStr(), {XPathText(shared)}), std::runtime_error);
        return;
    }

    const XText command = "--root-path \"" + XPathText(root / ".") + "\"";
    CmdlineParser parser(command.CStr());
    playeroptions::ApplyPathOptions(runtime.runtimeConfig, parser);
    use.Acquire(runtime.runtimeConfig.GetPath(eRootPath), {XPathText(shared)});
    ASSERT_TRUE(use);
    ASSERT_EQ(host->HasInstallationLock(), 1);
    runtime.runtimeConfig.SetPath(eRootPath, XPathText(other).CStr());
    size_t n = 0;
    ASSERT_EQ(host->GetPath(BP_PATH_ROOT, nullptr, 0, &n), BP_OK);
    XBuffer<char> path(n + 1);
    ASSERT_EQ(host->GetPath(BP_PATH_ROOT, path.Data(), path.Size(), &n), BP_OK);
    ASSERT_EQ(std::filesystem::u8path(path.Data()), std::filesystem::canonical(root));

    if (mode == "metadata")
    {
        BP_HostInfo info{};
        info.StructSize = sizeof(info);
        ASSERT_EQ(host->GetHostInfo(&info), BP_OK);
        EXPECT_EQ(info.Capabilities & (BP_HOST_CAP_CONFIG | BP_HOST_CAP_DISPLAY),
                  BP_HOST_CAP_CONFIG | BP_HOST_CAP_DISPLAY);
        EXPECT_STREQ(config->Header.InterfaceId, "player.config");
        EXPECT_STREQ(display->Header.InterfaceId, "player.display");
        for (const BP_InterfaceHeader *header : {&host->Header, &config->Header, &display->Header})
        {
            EXPECT_EQ(header->MajorVersion, 1);
            EXPECT_EQ(header->MinorVersion, 0);
        }
        const void *raw = nullptr;
        for (const char *id : {"ballance-player.host", "ballance-player.config", "ballance-player.display"})
            EXPECT_EQ(BP_GetHostInterface(id, 1, &raw), BP_ERROR_NOT_FOUND);
        bp_uint32_t count = 0;
        ASSERT_EQ(config->GetSettingCount(&count), BP_OK);
        EXPECT_GT(count, 0u);
        ASSERT_EQ(display->GetDriverCount(&count), BP_OK);
        EXPECT_EQ(count, 2u);
        std::ofstream(dir / "host.json") << host->GetCapabilities();
        std::ofstream(dir / "version") << info.VersionString << '\n' << info.VersionMajor << '.'
            << info.VersionMinor << '.' << info.VersionPatch << '.' << info.VersionTweak;
        PlayerLifecycleReleaseInstallation(use);
        return;
    }
    if (mode == "reader")
    {
        WaitForInstaller(dir);
        PlayerLifecycleReleaseInstallation(use);
        return;
    }
    ASSERT_TRUE(mode == "normal" || mode == "quarantine");
    int step = 0;
    ASSERT_EQ(host->RegisterCleanup(&step, AdvanceCleanup, CountCleanup), BP_OK);
    for (int cycle = 0; cycle < 2; ++cycle)
    {
        EXPECT_FALSE(PlayerLifecycleReady());
        EXPECT_TRUE(PlayerLifecycleReady());
    }
    PlayerLifecycleExit();
    PlayerLifecycleExit();
    EXPECT_EQ(step, 5);
    EXPECT_FALSE(PlayerLifecycleReady());
    EXPECT_EQ(host->CompleteCleanup(&n), BP_ERROR_INVALID_ARGUMENT);
    if (mode == "normal")
        EXPECT_EQ(host->CompleteCleanup(&step), BP_OK);
    PlayerLifecycleReleaseInstallation(use);
    if (mode == "quarantine")
    {
        EXPECT_FALSE(PlayerLifecycleCanStart());
        EXPECT_FALSE(PlayerLifecycleReady());
        // Even a new lease cannot resurrect the host after final quarantine.
        use.Acquire(XPathText(other).CStr(), {});
        ASSERT_TRUE(use);
        EXPECT_EQ(host->RegisterCleanup(&step, AdvanceCleanup, CountCleanup), BP_ERROR_NOT_READY);
        PlayerLifecycleReleaseInstallation(use);
        EXPECT_FALSE(InstallerFixture::TryUse({root}, true));
    }
    else
        EXPECT_TRUE(PlayerLifecycleCanStart());
    WaitForInstaller(dir);
}
