#include "XBuffer.h"
#include "XText.h"
#include "XPathText.h"
#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <tuple>


#include "GameConfig.h"
#include "GameData.h"
#include "Logger.h"
#include "UserLayout.h"
#include "Utils.h"

namespace fs = std::filesystem;

class GameDataTest : public ::testing::Test {
protected:
    void SetUp() override {
        root = fs::temp_directory_path() / "player_gamedata_test";
        fs::remove_all(root);
        fs::create_directories(root);
    }

    void TearDown() override {
        fs::remove_all(root);
    }

    static void Write(const fs::path &path, const XText &text) {
        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    }

    static XText Read(const fs::path &path) {
        std::ifstream stream(path, std::ios::binary);
        return XText(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }

    void MakeOriginalGame(const fs::path &dir) {
        Write(dir / "base.cmo", "cmo");
        Write(dir / "Database.tdb", "db");
        Write(dir / "3D Entities" / "Balls.nmo", "balls");
        Write(dir / "Sounds" / "Hit.wav", "hit");
        Write(dir / "Text" / "Menu.txt", "menu");
        Write(dir / "Textures" / "Sky.bmp", "sky");
        Write(dir / "Bin" / "Player.exe", "exe");
    }

    fs::path root;
};

class StartupPathTest : public GameDataTest, public ::testing::WithParamInterface<std::tuple<bool, const char *>> {};

TEST_P(StartupPathTest, ResolvesGameAndPersistsConfigAndLog) {
    const auto game = root / fs::u8path(std::get<1>(GetParam()));
    const auto runtime = std::get<0>(GetParam()) ? game / "Bin" : game;
    const auto ini = runtime / "Player.ini";
    MakeOriginalGame(game);
    Write(ini, "[Graphics]\nWidth = 1024\nHeight = 768\n");
    ASSERT_TRUE(gamedata::HasGameData(XPathText(game, true)));
    const auto previous = fs::current_path();
    fs::current_path(runtime);
    char absolute[4096];
    const bool found = utils::GetAbsolutePath(absolute, sizeof(absolute), "Player.ini", false);
    fs::current_path(previous);
    ASSERT_TRUE(found);
    EXPECT_TRUE(fs::equivalent(fs::u8path(absolute), ini));

    CGameConfig config;
    config.SetRuntimeBasePath(XPathText(runtime, true).CStr());
    ASSERT_TRUE(config.EnsureConfigPath());
    XString resolved;
    ASSERT_TRUE(config.ResolvePath(eRootPath, resolved, true));
    EXPECT_TRUE(fs::equivalent(fs::u8path(resolved.CStr()), game));
    EXPECT_TRUE(utils::DirectoryExists(resolved.CStr()));
    const XString cmo = utils::ResolvePathAgainstBase(resolved.CStr(), config.GetPath(eCmoPath), false);
    EXPECT_TRUE(utils::FileOrDirectoryExists(cmo.CStr()));
    EXPECT_TRUE(utils::FileOrDirectoryExists(config.GetPath(eConfigPath)));
    config.LoadFromIni();
    EXPECT_EQ(config.width, 1024);

    // A concurrent edit must be merged even when the path is outside the system code page.
    Write(ini, "[Graphics]\nWidth = 1024\nHeight = 900\n");
    fs::last_write_time(ini, fs::last_write_time(ini) + std::chrono::seconds(5));
    config.width = 1280;
    EXPECT_TRUE(config.SaveToIni());
    CGameConfig check;
    check.LoadFromIni(XPathText(ini, true).CStr());
    EXPECT_EQ(check.width, 1280);
    EXPECT_EQ(check.height, 900);

    const auto log = runtime / "Player.log";
    auto &logger = CLogger::Get();
    logger.Open(XPathText(log, true).CStr());
    logger.Info("first");
    logger.Close();
    logger.Open(XPathText(log, true).CStr(), false);
    logger.Info("second");
    logger.Close();
    EXPECT_NE(Read(log).Find("first"), XText::NPos);
    EXPECT_NE(Read(log).Find("second"), XText::NPos);
}

INSTANTIATE_TEST_SUITE_P(Layouts, StartupPathTest, ::testing::Combine(
    ::testing::Bool(), ::testing::Values("Game", u8"\u6e38\u620f", u8"\u6e38\u620f\U0001f3ae")));

TEST_F(GameDataTest, FindsMissingItems) {
    const fs::path source = root / "Ballance";
    MakeOriginalGame(source);
    EXPECT_TRUE(gamedata::FindMissingItems(XPathText(source)).IsEmpty());

    fs::remove_all(source / "Sounds");
    fs::remove(source / "Database.tdb");
    EXPECT_EQ(gamedata::FindMissingItems(XPathText(source)), (XBuffer<XText>{"Sounds", "Database.tdb"}));
}

TEST_F(GameDataTest, ImportsOnlyGameItemsAndKeepsDatabaseBackup) {
    const fs::path source = root / "Ballance";
    const fs::path game = root / "User" / "Game";
    MakeOriginalGame(source);

    XText error;
    ASSERT_TRUE(gamedata::ImportGameData(XPathText(source), XPathText(game), error)) << error;
    EXPECT_TRUE(gamedata::HasGameData(XPathText(game)));
    EXPECT_EQ(Read(game / "3D Entities" / "Balls.nmo"), "balls");
    EXPECT_EQ(Read(game / "Textures" / "Sky.bmp"), "sky");
    EXPECT_EQ(Read(game / "Database.tdb"), "db");
    EXPECT_EQ(Read(game / "Database.tdb.original"), "db");
    EXPECT_FALSE(fs::exists(game / "Bin"));
    EXPECT_FALSE(fs::exists(game / ".ballance-import"));
    EXPECT_TRUE(fs::exists(source / "base.cmo"));
}

TEST_F(GameDataTest, ReplacesGameItemsInAPackageAndKeepsItsRuntime) {
    const fs::path source = root / "Ballance";
    const fs::path package = root / "Package";
    MakeOriginalGame(source);
    Write(package / "Bin" / "Player.exe", "runtime");
    Write(package / "README.txt", "readme");
    Write(package / "Sounds" / "Old.wav", "old");
    Write(package / "Database.tdb", "old db");

    XText error;
    ASSERT_TRUE(gamedata::ImportGameData(XPathText(source), XPathText(package), error)) << error;
    EXPECT_EQ(Read(package / "Bin" / "Player.exe"), "runtime");
    EXPECT_EQ(Read(package / "README.txt"), "readme");
    EXPECT_FALSE(fs::exists(package / "Sounds" / "Old.wav"));
    EXPECT_EQ(Read(package / "Sounds" / "Hit.wav"), "hit");
    EXPECT_EQ(Read(package / "Database.tdb"), "db");
    EXPECT_EQ(Read(package / "Database.tdb.original"), "db");
}

TEST_F(GameDataTest, InstallsNextToThePlayerOrIntoTheUserFolder) {
    const fs::path package = root / "Package";
    fs::create_directories(package / "Bin");
    const XText bin = XPathText((package / "Bin")) + "/";
    EXPECT_EQ(fs::path(gamedata::GetInstallDirectory(bin, "").CStr()), package / "");

    // A flat layout keeps the data next to the player.
    Write(package / "Bin" / "base.cmo", "cmo");
    EXPECT_EQ(fs::path(gamedata::GetInstallDirectory(bin, "").CStr()), package / "Bin" / "");

    const fs::path app = root / "Ballance Installer.app" / "Contents" / "Resources";
    fs::create_directories(app);
    const XText user = XPathText((root / "Support" / "Ballance")) + "/";
    EXPECT_TRUE(gamedata::IsInAppBundle(XPathText(app)));
    EXPECT_FALSE(gamedata::IsInAppBundle(bin));
    EXPECT_EQ(fs::path(gamedata::GetInstallDirectory(XPathText(app), user).CStr()), fs::path(user.CStr()) / "Game" / "");
    EXPECT_EQ(gamedata::GetInstallDirectory(XPathText(app), ""), "");
}

TEST_F(GameDataTest, RefusesToImportTheGameFolderIntoItself) {
    const fs::path game = root / "Game";
    MakeOriginalGame(game);
    XText error;
    EXPECT_FALSE(gamedata::ImportGameData(XPathText(game), XPathText(game), error));
    EXPECT_FALSE(error.IsEmpty());
    EXPECT_TRUE(gamedata::HasGameData(XPathText(game)));
}

TEST_F(GameDataTest, AppliesUserLayout) {
    const XText resources = XPathText((root / "Ballance.app" / "Contents" / "Resources")) + "/";
    const XText user = XPathText((root / "Support" / "Ballance")) + "/";
    CGameConfig config;
    config.SetRuntimeBasePath(resources.CStr());
    userlayout::Apply(config, resources.CStr(), user.CStr());

    XString path;
    ASSERT_TRUE(config.ResolvePath(eConfigPath, path));
    EXPECT_EQ(fs::path(path.CStr()), fs::path(user.CStr()) / "Player.ini");
    ASSERT_TRUE(config.ResolvePath(eLogPath, path));
    EXPECT_EQ(fs::path(path.CStr()), fs::path(user.CStr()) / "Player.log");
    ASSERT_TRUE(config.ResolvePath(eDataPath, path));
    EXPECT_EQ(fs::path(utils::WithoutTrailingPathSeparator(path.CStr()).CStr()), fs::path(user.CStr()) / "Game");
    ASSERT_TRUE(config.ResolvePath(eBitmapPath, path));
    EXPECT_EQ(fs::path(utils::WithoutTrailingPathSeparator(path.CStr()).CStr()), fs::path(user.CStr()) / "Game" / "Textures");
    ASSERT_TRUE(config.ResolvePath(eBuildingBlockPath, path));
    EXPECT_EQ(fs::path(utils::WithoutTrailingPathSeparator(path.CStr()).CStr()), fs::path(resources.CStr()) / "BuildingBlocks");
}

TEST_F(GameDataTest, UnicodeImportAndSeedPreserveExistingFiles) {
    const fs::path source = root / fs::u8path(u8"\u539f\u7248");
    const fs::path dest = root / fs::u8path(u8"\u6e38\u620f");
    MakeOriginalGame(source);
    Write(source / "Textures" / fs::u8path(u8"\u96ea.bmp"), "snow");
    Write(source / "Player.ini", "seed");
    XText error;
    ASSERT_TRUE(gamedata::ImportGameData(XPathText(source, true), XPathText(dest, true), error)) << error;
    EXPECT_EQ(Read(dest / "Textures" / fs::u8path(u8"\u96ea.bmp")), "snow");
    const fs::path config = dest / "Player.ini";
    ASSERT_TRUE(userlayout::SeedConfig(XPathText(source, true).CStr(), XPathText(config, true).CStr()));
    EXPECT_EQ(Read(config), "seed");
    Write(config, "custom");
    ASSERT_TRUE(userlayout::SeedConfig(XPathText(source, true).CStr(), XPathText(config, true).CStr()));
    EXPECT_EQ(Read(config), "custom");
}

TEST_F(GameDataTest, ExistingImportIsNotDiscarded) {
    const fs::path source = root / "Source";
    const fs::path dest = root / "Game";
    MakeOriginalGame(source);
    Write(dest / ".ballance-import" / "unfinished", "keep");
    Write(dest / "base.cmo", "original");
    XText error;
    EXPECT_FALSE(gamedata::ImportGameData(XPathText(source), XPathText(dest), error));
    EXPECT_EQ(Read(dest / ".ballance-import" / "unfinished"), "keep");
    EXPECT_EQ(Read(dest / "base.cmo"), "original");
}

TEST_F(GameDataTest, SeedsUserConfigOnce) {
    const fs::path resources = root / "Resources";
    const fs::path user = root / "User";
    Write(resources / "Player.ini", "[Graphics]\nWidth = 1024\n");
    fs::create_directories(user);

    const XText config = XPathText((user / "Player.ini"));
    ASSERT_TRUE(userlayout::SeedConfig(XPathText(resources).CStr(), config.CStr()));
    EXPECT_EQ(Read(user / "Player.ini"), "[Graphics]\nWidth = 1024\n");

    Write(user / "Player.ini", "[Graphics]\nWidth = 800\n");
    ASSERT_TRUE(userlayout::SeedConfig(XPathText(resources).CStr(), config.CStr()));
    EXPECT_EQ(Read(user / "Player.ini"), "[Graphics]\nWidth = 800\n");
}

#if defined(__APPLE__)
TEST_F(GameDataTest, DetectsAppBundleWithoutGameData) {
    const fs::path contents = root / "Ballance.app" / "Contents";
    fs::create_directories(contents / "MacOS");
    fs::create_directories(contents / "Resources");
    const XText resources = XPathText((contents / "Resources")) + "/";
    EXPECT_TRUE(userlayout::UsesUserData(resources.CStr()));

    // A private build that embeds the game data keeps its in-bundle layout.
    Write(contents / "Resources" / "base.cmo", "cmo");
    EXPECT_FALSE(userlayout::UsesUserData(resources.CStr()));

    // A plain folder package is not a bundle.
    fs::create_directories(root / "Ballance" / "Bin");
    EXPECT_FALSE(userlayout::UsesUserData(XPathText((root / "Ballance" / "Bin")).CStr()));
}
#endif
