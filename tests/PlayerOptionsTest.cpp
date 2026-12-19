#include "XText.h"
#include "XPathText.h"
#include <gtest/gtest.h>
#include <filesystem>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif
// The legacy Windows limit the long-path cases exceed on every platform.
#ifndef MAX_PATH
#define MAX_PATH 260
#endif

#include "CmdlineParser.h"
#include "GameConfig.h"
#include "PlayerOptions.h"
#include "PlayerThreadScheduling.h"
#include "Utils.h"

namespace fs = std::filesystem;

#ifdef BALLANCE_HAS_CPU_SETS
TEST(PlayerThreadSchedulingTest, KeepsAllTopRankedCoresAndTheirSiblings) {
    SYSTEM_CPU_SET_INFORMATION sets[8] = {};
    for (unsigned i = 0; i < 8; ++i) {
        sets[i].Size = sizeof(sets[i]);
        sets[i].Type = CpuSetInformation;
        sets[i].CpuSet.CoreIndex = BYTE(i / 2);
        sets[i].CpuSet.Id = 17 + i;
        sets[i].CpuSet.EfficiencyClass = i < 6 ? 1 : 0;
        sets[i].CpuSet.SchedulingClass = i < 2 ? 1 : 2;
    }
    const auto selected = player_scheduling::SelectCores(sets, sizeof(sets));
    ASSERT_EQ(4u, selected.count);
    for (unsigned i = 0; i < selected.count; ++i)
        EXPECT_EQ(19u + i, selected.ids[i]);
    sets[0].CpuSet.SchedulingClass = sets[1].CpuSet.SchedulingClass = 2;
    EXPECT_EQ(0u, player_scheduling::SelectCores(sets, sizeof(sets)).count);
}

TEST(PlayerThreadSchedulingTest, RejectsPartialOrReservedTopologies) {
    SYSTEM_CPU_SET_INFORMATION sets[2] = {};
    for (unsigned i = 0; i < 2; ++i) {
        sets[i].Size = sizeof(sets[i]);
        sets[i].Type = CpuSetInformation;
        sets[i].CpuSet.CoreIndex = BYTE(i);
        sets[i].CpuSet.SchedulingClass = BYTE(i);
    }
    ASSERT_EQ(1u, player_scheduling::SelectCores(sets, sizeof(sets)).count);
    EXPECT_EQ(0u, player_scheduling::SelectCores(sets, sizeof(sets) - 1).count);
    sets[1].CpuSet.Allocated = 1;
    EXPECT_EQ(0u, player_scheduling::SelectCores(sets, sizeof(sets)).count);
    sets[1].CpuSet.Allocated = 0;
    sets[1].CpuSet.Group = 1;
    EXPECT_EQ(0u, player_scheduling::SelectCores(sets, sizeof(sets)).count);
    sets[1].CpuSet.Group = 0;
    sets[1].Size = 0;
    EXPECT_EQ(0u, player_scheduling::SelectCores(sets, sizeof(sets)).count);
}

TEST(PlayerThreadSchedulingTest, RestoresThreadSelectionOnExit) {
    auto query = reinterpret_cast<decltype(&GetThreadSelectedCpuSets)>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadSelectedCpuSets"));
    if (!query) GTEST_SKIP();
    ULONG ids[player_scheduling::PreferredCores::Capacity], count = 0;
    HANDLE thread = GetCurrentThread();
    ASSERT_TRUE(query(thread, ids, player_scheduling::PreferredCores::Capacity, &count));
    if (count) GTEST_SKIP();
    {
        player_scheduling::ScopedPreferredCores preferred;
        if (!preferred.Apply()) GTEST_SKIP();
        ASSERT_TRUE(query(thread, ids, player_scheduling::PreferredCores::Capacity, &count));
        EXPECT_GT(count, 0u);
        player_scheduling::ScopedPreferredCores nested;
        EXPECT_FALSE(nested.Apply());
    }
    ASSERT_TRUE(query(thread, ids, player_scheduling::PreferredCores::Capacity, &count));
    EXPECT_EQ(0u, count);
}
#endif

namespace {
struct PathOptionCase {
    const char *option;
    PathCategory category;
    const char *value;
};

const PathOptionCase kPathOptionCases[] = {
    {"--config", eConfigPath, "custom.ini"},
    {"--log", eLogPath, "custom.log"},
    {"--cmo", eCmoPath, "custom.cmo"},
    {"--root-path", eRootPath, "root"},
    {"--plugin-path", ePluginPath, "plugins"},
    {"--render-engine-path", eRenderEnginePath, "renderengines"},
    {"--manager-path", eManagerPath, "managers"},
    {"--building-block-path", eBuildingBlockPath, "buildingblocks"},
    {"--sound-path", eSoundPath, "sounds"},
    {"--bitmap-path", eBitmapPath, "textures"},
    {"--data-path", eDataPath, "data"},
};
}

TEST(PlayerOptionsTest, AppliesConfigOptionsFromLongAndShortOptions) {
    CmdlineParser parser("--verbose --width=800 --height 600 --clip-cursor -C");
    CGameConfig config;

    playeroptions::ApplyConfigOptions(config, parser);

    EXPECT_TRUE(config.verbose);
    EXPECT_EQ(config.width, 800);
    EXPECT_EQ(config.height, 600);
    EXPECT_TRUE(config.clipCursor);
    EXPECT_TRUE(config.childWindowRendering);
}

TEST(PlayerOptionsTest, CommandLineConfigOptionsApplyOnlyToRuntimeCopy) {
    CmdlineParser parser("--width=800 --height 600 --fullscreen");
    CGameConfig persistentConfig;
    persistentConfig.width = 640;
    persistentConfig.height = 480;
    persistentConfig.fullscreen = false;

    CGameConfig runtimeConfig = persistentConfig;

    playeroptions::ApplyConfigOptions(runtimeConfig, parser);

    EXPECT_EQ(runtimeConfig.width, 800);
    EXPECT_EQ(runtimeConfig.height, 600);
    EXPECT_TRUE(runtimeConfig.fullscreen);
    EXPECT_EQ(persistentConfig.width, 640);
    EXPECT_EQ(persistentConfig.height, 480);
    EXPECT_FALSE(persistentConfig.fullscreen);
}

TEST(PlayerOptionsTest, RuntimeOptionsCanOverrideCompositionPath) {
    CmdlineParser parser("--cmo custom.cmo --width=800");
    CGameConfig persistentConfig;
    persistentConfig.SetPath(eCmoPath, "base.cmo");
    persistentConfig.width = 640;

    CGameConfig runtimeConfig = persistentConfig;

    playeroptions::ApplyRuntimeOptions(runtimeConfig, parser);

    EXPECT_STREQ(runtimeConfig.GetPath(eCmoPath), "custom.cmo");
    EXPECT_EQ(runtimeConfig.width, 800);
    EXPECT_STREQ(persistentConfig.GetPath(eCmoPath), "base.cmo");
    EXPECT_EQ(persistentConfig.width, 640);
}

TEST(PlayerOptionsTest, AppliesPathOptionsWithoutResettingFilePaths) {
    CmdlineParser parser("--log custom.log --config custom.ini --root-path ..\\");
    CGameConfig config;

    playeroptions::ApplyPathOptions(config, parser);

    EXPECT_STREQ(config.GetPath(eLogPath), "custom.log");
    EXPECT_STREQ(config.GetPath(eConfigPath), "custom.ini");
}

TEST(PlayerOptionsTest, ConfigPathDoesNotStopFurtherPathScanning) {
    CmdlineParser parser("--config custom.ini --log custom.log");
    CGameConfig config;

    playeroptions::ApplyPathOptions(config, parser);

    EXPECT_STREQ(config.GetPath(eConfigPath), "custom.ini");
    EXPECT_STREQ(config.GetPath(eLogPath), "custom.log");
}

TEST(PlayerOptionsTest, AppliesEveryDocumentedPathOption) {
    fs::path testRoot = fs::temp_directory_path() / "playeroptions_all_paths";
    fs::remove_all(testRoot);
    fs::create_directories(testRoot);

    XText cmdline;
    for (const auto &testCase : kPathOptionCases) {
        fs::path valuePath = testRoot / testCase.value;
        if (testCase.category >= eRootPath)
            fs::create_directories(valuePath);

        cmdline += testCase.option;
        cmdline += " \"";
        cmdline += XPathText(valuePath);
        cmdline += "\" ";
    }

    CmdlineParser parser(cmdline.CStr());
    CGameConfig config;

    playeroptions::ApplyPathOptions(config, parser);

    for (const auto &testCase : kPathOptionCases) {
        fs::path valuePath = testRoot / testCase.value;
        EXPECT_STREQ(config.GetPath(testCase.category), XPathText(valuePath).CStr()) << testCase.option;
        EXPECT_TRUE(playeroptions::HasPathOption(testCase.option)) << testCase.option;
    }

    fs::remove_all(testRoot);
}

TEST(PlayerOptionsTest, ExplicitDirectoryPathOptionsDoNotRequireExistingDirectories) {
    fs::path testRoot = fs::temp_directory_path() / "playeroptions_missing_paths";
    fs::remove_all(testRoot);

    const PathOptionCase directoryPathOptions[] = {
        {"--root-path", eRootPath, "missing-root"},
        {"--plugin-path", ePluginPath, "missing-plugins"},
        {"--render-engine-path", eRenderEnginePath, "missing-renderengines"},
        {"--manager-path", eManagerPath, "missing-managers"},
        {"--building-block-path", eBuildingBlockPath, "missing-buildingblocks"},
        {"--sound-path", eSoundPath, "missing-sounds"},
        {"--bitmap-path", eBitmapPath, "missing-textures"},
        {"--data-path", eDataPath, "missing-data"},
    };

    XText cmdline;
    for (const auto &testCase : directoryPathOptions) {
        fs::path valuePath = testRoot / testCase.value;
        cmdline += testCase.option;
        cmdline += " \"";
        cmdline += XPathText(valuePath);
        cmdline += "\" ";
    }

    CmdlineParser parser(cmdline.CStr());
    CGameConfig config;

    playeroptions::ApplyPathOptions(config, parser);

    for (const auto &testCase : directoryPathOptions) {
        fs::path valuePath = testRoot / testCase.value;
        EXPECT_STREQ(config.GetPath(testCase.category), XPathText(valuePath).CStr()) << testCase.option;
    }
}

TEST(PlayerOptionsTest, CompositionPathDoesNotRecomputeRootDerivedPaths) {
    CmdlineParser parser("--cmo custom.cmo");
    CGameConfig config;
    const XText rootPath = config.GetPath(eRootPath);
    const XText dataPath = config.GetPath(eDataPath);
    const XText soundPath = config.GetPath(eSoundPath);
    const XText bitmapPath = config.GetPath(eBitmapPath);

    playeroptions::ApplyPathOptions(config, parser);

    EXPECT_STREQ(config.GetPath(eCmoPath), "custom.cmo");
    EXPECT_EQ(config.GetPath(eRootPath), rootPath);
    EXPECT_EQ(config.GetPath(eDataPath), dataPath);
    EXPECT_EQ(config.GetPath(eSoundPath), soundPath);
    EXPECT_EQ(config.GetPath(eBitmapPath), bitmapPath);
}

TEST(PlayerOptionsTest, RootPathRecomputesImplicitDependentPaths) {
    fs::path testRoot = fs::temp_directory_path() / "playeroptions_root";
    fs::create_directories(testRoot / "Plugins");
    fs::create_directories(testRoot / "RenderEngines");
    fs::create_directories(testRoot / "Managers");
    fs::create_directories(testRoot / "BuildingBlocks");
    fs::create_directories(testRoot / "Sounds");
    fs::create_directories(testRoot / "Textures");

    XText cmdline = "--root-path \"" + XPathText(testRoot) + "\"";
    CmdlineParser parser(cmdline.CStr());
    CGameConfig config;

    playeroptions::ApplyPathOptions(config, parser);

    EXPECT_STREQ(config.GetPath(ePluginPath), utils::JoinPath(XPathText(testRoot).CStr(), "Plugins\\", true).CStr());
    EXPECT_STREQ(config.GetPath(eRenderEnginePath), utils::JoinPath(XPathText(testRoot).CStr(), "RenderEngines\\", true).CStr());
    EXPECT_STREQ(config.GetPath(eManagerPath), utils::JoinPath(XPathText(testRoot).CStr(), "Managers\\", true).CStr());
    EXPECT_STREQ(config.GetPath(eBuildingBlockPath), utils::JoinPath(XPathText(testRoot).CStr(), "BuildingBlocks\\", true).CStr());
    EXPECT_STREQ(config.GetPath(eSoundPath), utils::JoinPath(XPathText(testRoot).CStr(), "Sounds\\", true).CStr());
    EXPECT_STREQ(config.GetPath(eBitmapPath), utils::JoinPath(XPathText(testRoot).CStr(), "Textures\\", true).CStr());
    EXPECT_STREQ(config.GetPath(eDataPath), utils::JoinPath(XPathText(testRoot).CStr(), "", true).CStr());

    fs::remove_all(testRoot);
}

TEST(PlayerOptionsTest, LongRootPathRecomputesImplicitDependentPathsWithoutTruncation) {
    // The root fits in MAX_PATH; its Plugins directory does not.
    const fs::path temp = fs::temp_directory_path();
    XText longName(static_cast<size_t>(MAX_PATH) - 8 - XPathText(temp).Size(), 'r');
    fs::path testRoot = temp / longName.CStr();
    XText rootString = XPathText(testRoot);
    ASSERT_LT(rootString.Size(), static_cast<size_t>(MAX_PATH));

    XText cmdline = "--root-path \"" + rootString + "\"";
    CmdlineParser parser(cmdline.CStr());
    CGameConfig config;

    playeroptions::ApplyPathOptions(config, parser);

    XText expectedPluginPath = utils::JoinPath(rootString.CStr(), "Plugins\\", true).CStr();
    ASSERT_GT(expectedPluginPath.Size(), static_cast<size_t>(MAX_PATH));
    EXPECT_STREQ(config.GetPath(ePluginPath), expectedPluginPath.CStr());
}

TEST(PlayerOptionsTest, ExplicitDependentPathOverridesRootPathDerivedPath) {
    fs::path testRoot = fs::temp_directory_path() / "playeroptions_root_explicit";
    fs::path customPlugins = fs::temp_directory_path() / "playeroptions_custom_plugins";
    fs::create_directories(testRoot / "RenderEngines");
    fs::create_directories(testRoot / "Managers");
    fs::create_directories(testRoot / "BuildingBlocks");
    fs::create_directories(testRoot / "Sounds");
    fs::create_directories(testRoot / "Textures");
    fs::create_directories(customPlugins);

    XText cmdline = "--root-path \"" + XPathText(testRoot) + "\" --plugin-path \"" + XPathText(customPlugins) + "\"";
    CmdlineParser parser(cmdline.CStr());
    CGameConfig config;

    playeroptions::ApplyPathOptions(config, parser);

    EXPECT_STREQ(config.GetPath(ePluginPath), XPathText(customPlugins).CStr());

    EXPECT_STREQ(config.GetPath(eRenderEnginePath), utils::JoinPath(XPathText(testRoot).CStr(), "RenderEngines\\", true).CStr());

    fs::remove_all(testRoot);
    fs::remove_all(customPlugins);
}

TEST(PlayerOptionsTest, ExposesMetadataForConfigAndPathOptions) {
    EXPECT_GT(playeroptions::GetConfigOptionCount(), 20);
    EXPECT_GT(playeroptions::GetPathOptionCount(), 5);
    EXPECT_TRUE(playeroptions::HasConfigOption("--clip-cursor", '\0'));
    EXPECT_TRUE(playeroptions::HasConfigOption("--child-window-rendering", 'C'));
    EXPECT_FALSE(playeroptions::HasConfigOption("--child-window-rendering", 's'));
    EXPECT_TRUE(playeroptions::HasPathOption("--log"));
}

TEST(PlayerOptionsTest, NamedRasterizerOverridesConfig) {
    CGameConfig config;
    config.rasterizer = "null";
    config.driver = 7;
    CmdlineParser parser("--rasterizer sdlgpu");
    EXPECT_TRUE(playeroptions::ApplyConfigOptions(config, parser));
    EXPECT_STREQ(config.rasterizer.CStr(), "sdlgpu");
}

TEST(PlayerOptionsTest, SupportsAutomaticAndNamedGraphicsSelection) {
    for (const char *name : {"auto", "opengl", "webgpu"}) {
        CGameConfig config;
        XText command = XText("--rasterizer ") + name;
        CmdlineParser parser(command.CStr());
        ASSERT_TRUE(playeroptions::ApplyConfigOptions(config, parser));
        EXPECT_STREQ(config.rasterizer.CStr(), name);
    }
}

TEST(PlayerOptionsTest, NumericDriverOverridesNamedConfig) {
    CGameConfig config;
    config.rasterizer = "sdlgpu";
    CmdlineParser parser("--video-driver 2");
    EXPECT_TRUE(playeroptions::ApplyConfigOptions(config, parser));
    EXPECT_TRUE(config.rasterizer.IsEmpty());
    EXPECT_EQ(config.driver, 2);
}

TEST(PlayerOptionsTest, RejectsConflictingAndInvalidRasterizerSelectors) {
    for (const char *command : {"--rasterizer sdlgpu --video-driver 1", "-v 0 --rasterizer null",
                                 "--rasterizer unknown", "--rasterizer bgfx", "--rasterizer", "--video-driver",
                                 "--video-driver abc"}) {
        CGameConfig config;
        CmdlineParser parser(command);
        EXPECT_FALSE(playeroptions::ApplyConfigOptions(config, parser)) << command;
    }
}

TEST(PlayerOptionsTest, RasterizerSelectorsAreIndependentOfDisplayLabels) {
    for (const char *name : {"sdlgpu", "opengl", "webgpu", "null", "auto"})
        EXPECT_TRUE(playeroptions::IsRasterizerName(name)) << name;
    for (const char *label : {"OpenGL Driver", "WebGPU Driver", "SDL_gpu Driver", "NULL Rasterizer", "unrelated"})
        EXPECT_FALSE(playeroptions::IsRasterizerName(label)) << label;
}
