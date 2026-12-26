// Included by HostApiTest.cpp. host_process.py coordinates real readers and writers.
// Each worker owns its own host singleton, CK shutdown state and OS locks.
#include "CmdlineParser.h"
#include "PlayerOptions.h"
#include <cstdlib>
#include <iostream>

TEST_F(HostApiTest, DISABLED_Process)
{
    ASSERT_NE(std::getenv("BP_CASE"), nullptr);
    ASSERT_NE(std::getenv("BP_SANDBOX"), nullptr);
    const std::string mode = std::getenv("BP_CASE");
    const fs::path dir = std::getenv("BP_SANDBOX");
    namespace pl = InstallerFixture;
    auto &use = TestInstallation();
    const auto root = dir / "A";
    const auto shared = dir / "shared" / "Plugins";
    const auto mods = root / "ModLoader" / "Mods";
    const auto other = dir / "B";
    const auto wait = [&] {
        std::ofstream(dir / "ready") << "ok";
        EXPECT_EQ(std::cin.get(), 'x');
    };
    if (mode == "absent")
    {
        EXPECT_THROW(use.Acquire(root.string().c_str(), {}), std::runtime_error);
        return;
    }
    if (mode == "parent")
    {
        use.Acquire(root.string().c_str(), {(root / "ModLoader/Plugins").string()});
        ASSERT_TRUE(use);
        wait();
        return;
    }
    if (mode == "nested" || mode == "released")
    {
        auto writer = pl::TryUse({other, root / "ModLoader/Plugins"}, true);
        EXPECT_EQ(bool(writer), mode == "released");
        if (mode == "nested")
            EXPECT_FALSE(pl::TryUse({mods}, true));
        return;
    }
    if (mode == "alias-blocked" || mode == "alias-free")
    {
        auto writer = pl::TryUse({other, dir / "linked"}, true);
        EXPECT_EQ(bool(writer), mode == "alias-free");
        return;
    }
    if (mode == "check")
    {
        EXPECT_FALSE(pl::TryUse({shared / ".", other}, true));
        EXPECT_FALSE(pl::TryUse({root}, true));
        EXPECT_FALSE(pl::TryUse({mods}, true));
        EXPECT_TRUE(pl::TryUse({other, shared}));
        EXPECT_TRUE(pl::TryUse({other}, true));
        return;
    }
    if (mode == "free")
    {
        EXPECT_TRUE(pl::TryUse({shared, root, mods}, true));
        return;
    }
    if (mode == "writer" || mode == "interrupt")
    {
        auto writer = pl::TryUse({shared, other}, true);
        ASSERT_TRUE(writer);
        if (mode == "writer")
            wait();
        else
            for (auto &path : writer.markers)
                std::ofstream(path) << "pending";
        return;
    }
    if (mode == "busy")
    {
        use.Acquire(root.string().c_str(), {shared.string()});
        EXPECT_FALSE(use);
        return;
    }
    if (mode == "pending")
    {
        EXPECT_THROW(use.Acquire(root.string().c_str(), {shared.string()}), std::runtime_error);
        return;
    }

    const auto command = "--root-path \"" + (root / ".").string() + "\"";
    CmdlineParser parser(command.c_str());
    playeroptions::ApplyPathOptions(runtime.runtimeConfig, parser);
    use.Acquire(runtime.runtimeConfig.GetPath(eRootPath), {shared.string()});
    ASSERT_TRUE(use);
    ASSERT_EQ(host->HasInstallationLock(), 1);
    runtime.runtimeConfig.SetPath(eRootPath, other.string().c_str());
    size_t n = 0;
    ASSERT_EQ(host->GetPath(BP_PATH_ROOT, nullptr, 0, &n), BP_OK);
    std::vector<char> path(n + 1);
    ASSERT_EQ(host->GetPath(BP_PATH_ROOT, path.data(), path.size(), &n), BP_OK);
    ASSERT_EQ(fs::u8path(path.data()), fs::canonical(root));

    if (mode == "metadata")
    {
        BP_HostInfo info{};
        info.StructSize = sizeof(info);
        ASSERT_EQ(host->GetHostInfo(&info), BP_OK);
        EXPECT_EQ(info.Capabilities & (BP_HOST_CAP_CONFIG | BP_HOST_CAP_DISPLAY),
                  BP_HOST_CAP_CONFIG | BP_HOST_CAP_DISPLAY);
        EXPECT_STREQ(config->Header.InterfaceId, "player.config");
        EXPECT_STREQ(display->Header.InterfaceId, "player.display");
        for (auto header : {&host->Header, &config->Header, &display->Header})
        {
            EXPECT_EQ(header->MajorVersion, 1);
            EXPECT_EQ(header->MinorVersion, 0);
        }
        const void *raw = nullptr;
        for (auto id : {"ballance-player.host", "ballance-player.config", "ballance-player.display"})
            EXPECT_EQ(BP_GetHostInterface(id, 1, &raw), BP_ERROR_NOT_FOUND);
        bp_uint32_t count = 0;
        ASSERT_EQ(config->GetSettingCount(&count), BP_OK);
        EXPECT_GT(count, 0u);
        ASSERT_EQ(display->GetDriverCount(&count), BP_OK);
        EXPECT_EQ(count, 2u);
        std::ofstream(dir / "host.json") << host->GetCapabilities();
        std::ofstream(dir / "version") << info.VersionString << '\n' << info.VersionMajor << '.'
            << info.VersionMinor << '.' << info.VersionPatch << '.' << info.VersionTweak;
        PlayerLifecycle::ReleaseInstallation(use);
        return;
    }
    if (mode == "reader")
    {
        wait();
        PlayerLifecycle::ReleaseInstallation(use);
        return;
    }
    ASSERT_TRUE(mode == "normal" || mode == "quarantine");
    int step = 0;
    auto advance = +[](void *p) -> bp_int32_t {
        return ++*static_cast<int *>(p) % 2 ? BP_ERROR_BUSY : BP_OK;
    };
    auto notify = +[](void *p) { ++*static_cast<int *>(p); };
    ASSERT_EQ(host->RegisterCleanup(&step, advance, notify), BP_OK);
    for (int cycle = 0; cycle < 2; ++cycle)
    {
        EXPECT_FALSE(PlayerLifecycle::Ready());
        EXPECT_TRUE(PlayerLifecycle::Ready());
    }
    PlayerLifecycle::Exit();
    PlayerLifecycle::Exit();
    EXPECT_EQ(step, 5);
    EXPECT_FALSE(PlayerLifecycle::Ready());
    EXPECT_EQ(host->CompleteCleanup(&n), BP_ERROR_INVALID_ARGUMENT);
    if (mode == "normal")
        EXPECT_EQ(host->CompleteCleanup(&step), BP_OK);
    PlayerLifecycle::ReleaseInstallation(use);
    if (mode == "quarantine")
    {
        EXPECT_FALSE(PlayerLifecycle::CanStart());
        EXPECT_FALSE(PlayerLifecycle::Ready());
        // Even a new lease cannot resurrect the host after final quarantine.
        use.Acquire(other.string().c_str(), {});
        ASSERT_TRUE(use);
        EXPECT_EQ(host->RegisterCleanup(&step, advance, notify), BP_ERROR_NOT_READY);
        PlayerLifecycle::ReleaseInstallation(use);
        EXPECT_FALSE(pl::TryUse({root}, true));
    }
    else
        EXPECT_TRUE(PlayerLifecycle::CanStart());
    wait();
}
