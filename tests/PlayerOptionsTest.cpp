#include "XText.h"
#include "XPathText.h"
#include <gtest/gtest.h>
#include <filesystem>
#include <SDL3/SDL_timer.h>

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
#include "Utils.h"


struct PathOptionCase {
    const char *option;
    PathCategory category;
    const char *value;
};

static const PathOptionCase kPathOptionCases[] = {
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

TEST(PlayerOptionsTest, DisablesLifeHudFixIndependently) {
    CmdlineParser parser("--disable-life-hud-fix");
    CGameConfig config;
    playeroptions::ApplyConfigOptions(config, parser);
    EXPECT_FALSE(config.fixLifeHud);
    EXPECT_TRUE(config.applyHotfix);
}

TEST(PlayerOptionsTest, WidescreenDoesNotChangeLegacyResolutionOptions) {
    CGameConfig config;
    CmdlineParser unlock("--unlock-widescreen");
    ASSERT_TRUE(playeroptions::ApplyConfigOptions(config, unlock));
    EXPECT_TRUE(config.unlockWidescreen);
    EXPECT_FALSE(config.widescreen);

    CGameConfig saved;
    CGameConfig runtime = saved;
    CmdlineParser wide("--widescreen --width 1920 --height 1080");
    ASSERT_TRUE(playeroptions::ApplyRuntimeOptions(runtime, wide));
    EXPECT_TRUE(runtime.widescreen);
    EXPECT_FALSE(saved.widescreen);
    EXPECT_FALSE(runtime.unlockWidescreen);
    EXPECT_FALSE(runtime.unlockHighResolution);
    EXPECT_EQ(1920, runtime.width);
    EXPECT_EQ(1080, runtime.height);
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

TEST(PlayerOptionsTest, AppliesUtf8ArgvWithoutRecodingOrSplittingPaths) {
    char program[] = "Player";
    char configArg[] = "--config", logArg[] = "--log", rootArg[] = "--root-path";
    char configPath[] = u8"\u8bbe\u7f6e \U0001f3ae.ini";
    char logPath[] = u8"\u65e5\u5fd7 \U0001f3ae.log";
    char rootPath[] = u8"Game \u6e38\u620f\U0001f3ae";
    char *args[] = {program, rootArg, rootPath, logArg, logPath, configArg, configPath, nullptr};
    CmdlineParser parser(7, args);
    CGameConfig config;
    playeroptions::ApplyPathOptions(config, parser);
    EXPECT_STREQ(config.GetPath(eConfigPath), configPath);
    EXPECT_STREQ(config.GetPath(eLogPath), logPath);
    EXPECT_STREQ(config.GetPath(eRootPath), rootPath);
    EXPECT_STREQ(config.GetPath(eSoundPath), utils::JoinPath(rootPath, "Sounds", true).CStr());
}

TEST(PlayerOptionsTest, ConfigPathDoesNotStopFurtherPathScanning) {
    CmdlineParser parser("--config custom.ini --log custom.log");
    CGameConfig config;

    playeroptions::ApplyPathOptions(config, parser);

    EXPECT_STREQ(config.GetPath(eConfigPath), "custom.ini");
    EXPECT_STREQ(config.GetPath(eLogPath), "custom.log");
}

TEST(PlayerOptionsTest, AppliesEveryDocumentedPathOption) {
    std::filesystem::path testRoot = std::filesystem::temp_directory_path() / ("playeroptions_all_paths-" + XNumberText(SDL_GetTicksNS())).CStr();
    std::filesystem::remove_all(testRoot);
    std::filesystem::create_directories(testRoot);

    XText cmdline;
    for (const PathOptionCase &testCase : kPathOptionCases) {
        std::filesystem::path valuePath = testRoot / testCase.value;
        if (testCase.category >= eRootPath)
            std::filesystem::create_directories(valuePath);

        cmdline += testCase.option;
        cmdline += " \"";
        cmdline += XPathText(valuePath);
        cmdline += "\" ";
    }

    CmdlineParser parser(cmdline.CStr());
    CGameConfig config;

    playeroptions::ApplyPathOptions(config, parser);

    for (const PathOptionCase &testCase : kPathOptionCases) {
        std::filesystem::path valuePath = testRoot / testCase.value;
        EXPECT_STREQ(config.GetPath(testCase.category), XPathText(valuePath).CStr()) << testCase.option;
        EXPECT_TRUE(playeroptions::HasPathOption(testCase.option)) << testCase.option;
    }

    std::filesystem::remove_all(testRoot);
}

TEST(PlayerOptionsTest, ExplicitDirectoryPathOptionsDoNotRequireExistingDirectories) {
    std::filesystem::path testRoot = std::filesystem::temp_directory_path() / ("playeroptions_missing_paths-" + XNumberText(SDL_GetTicksNS())).CStr();
    std::filesystem::remove_all(testRoot);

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
    for (const PathOptionCase &testCase : directoryPathOptions) {
        std::filesystem::path valuePath = testRoot / testCase.value;
        cmdline += testCase.option;
        cmdline += " \"";
        cmdline += XPathText(valuePath);
        cmdline += "\" ";
    }

    CmdlineParser parser(cmdline.CStr());
    CGameConfig config;

    playeroptions::ApplyPathOptions(config, parser);

    for (const PathOptionCase &testCase : directoryPathOptions) {
        std::filesystem::path valuePath = testRoot / testCase.value;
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
    std::filesystem::path testRoot = std::filesystem::temp_directory_path() / ("playeroptions_root-" + XNumberText(SDL_GetTicksNS())).CStr();
    std::filesystem::create_directories(testRoot / "Plugins");
    std::filesystem::create_directories(testRoot / "RenderEngines");
    std::filesystem::create_directories(testRoot / "Managers");
    std::filesystem::create_directories(testRoot / "BuildingBlocks");
    std::filesystem::create_directories(testRoot / "Sounds");
    std::filesystem::create_directories(testRoot / "Textures");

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

    std::filesystem::remove_all(testRoot);
}

TEST(PlayerOptionsTest, LongRootPathRecomputesImplicitDependentPathsWithoutTruncation) {
    // The root fits in MAX_PATH; its Plugins directory does not.
    const std::filesystem::path temp = std::filesystem::temp_directory_path();
    ASSERT_LT(XPathText(temp).Size(), static_cast<size_t>(MAX_PATH - 8));
    XText longName(static_cast<size_t>(MAX_PATH) - 8 - XPathText(temp).Size(), 'r');
    std::filesystem::path testRoot = temp / longName.CStr();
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
    std::filesystem::path testRoot = std::filesystem::temp_directory_path() / ("playeroptions_root_explicit-" + XNumberText(SDL_GetTicksNS())).CStr();
    std::filesystem::path customPlugins = std::filesystem::temp_directory_path() / ("playeroptions_custom_plugins-" + XNumberText(SDL_GetTicksNS())).CStr();
    std::filesystem::create_directories(testRoot / "RenderEngines");
    std::filesystem::create_directories(testRoot / "Managers");
    std::filesystem::create_directories(testRoot / "BuildingBlocks");
    std::filesystem::create_directories(testRoot / "Sounds");
    std::filesystem::create_directories(testRoot / "Textures");
    std::filesystem::create_directories(customPlugins);

    XText cmdline = "--root-path \"" + XPathText(testRoot) + "\" --plugin-path \"" + XPathText(customPlugins) + "\"";
    CmdlineParser parser(cmdline.CStr());
    CGameConfig config;

    playeroptions::ApplyPathOptions(config, parser);

    EXPECT_STREQ(config.GetPath(ePluginPath), XPathText(customPlugins).CStr());

    EXPECT_STREQ(config.GetPath(eRenderEnginePath), utils::JoinPath(XPathText(testRoot).CStr(), "RenderEngines\\", true).CStr());

    std::filesystem::remove_all(testRoot);
    std::filesystem::remove_all(customPlugins);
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
