#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "GameConfig.h"
#include "GameData.h"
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

    static void Write(const fs::path &path, const std::string &text) {
        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    }

    static std::string Read(const fs::path &path) {
        std::ifstream stream(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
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

TEST_F(GameDataTest, FindsMissingItems) {
    const fs::path source = root / "Ballance";
    MakeOriginalGame(source);
    EXPECT_TRUE(gamedata::FindMissingItems(source.string()).empty());

    fs::remove_all(source / "Sounds");
    fs::remove(source / "Database.tdb");
    EXPECT_EQ(gamedata::FindMissingItems(source.string()), (std::vector<std::string>{"Sounds", "Database.tdb"}));
}

TEST_F(GameDataTest, ImportsOnlyGameItemsAndKeepsDatabaseBackup) {
    const fs::path source = root / "Ballance";
    const fs::path game = root / "User" / "Game";
    MakeOriginalGame(source);

    std::string error;
    ASSERT_TRUE(gamedata::ImportGameData(source.string(), game.string(), error)) << error;
    EXPECT_TRUE(gamedata::HasGameData(game.string()));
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

    std::string error;
    ASSERT_TRUE(gamedata::ImportGameData(source.string(), package.string(), error)) << error;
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
    const std::string bin = (package / "Bin").string() + "/";
    EXPECT_EQ(fs::path(gamedata::GetInstallDirectory(bin, "")), package / "");

    // A flat layout keeps the data next to the player.
    Write(package / "Bin" / "base.cmo", "cmo");
    EXPECT_EQ(fs::path(gamedata::GetInstallDirectory(bin, "")), package / "Bin" / "");

    const fs::path app = root / "Ballance Installer.app" / "Contents" / "Resources";
    fs::create_directories(app);
    const std::string user = (root / "Support" / "Ballance").string() + "/";
    EXPECT_TRUE(gamedata::IsInAppBundle(app.string()));
    EXPECT_FALSE(gamedata::IsInAppBundle(bin));
    EXPECT_EQ(fs::path(gamedata::GetInstallDirectory(app.string(), user)), fs::path(user) / "Game" / "");
    EXPECT_EQ(gamedata::GetInstallDirectory(app.string(), ""), "");
}

TEST_F(GameDataTest, RefusesToImportTheGameFolderIntoItself) {
    const fs::path game = root / "Game";
    MakeOriginalGame(game);
    std::string error;
    EXPECT_FALSE(gamedata::ImportGameData(game.string(), game.string(), error));
    EXPECT_FALSE(error.empty());
    EXPECT_TRUE(gamedata::HasGameData(game.string()));
}

TEST_F(GameDataTest, AppliesUserLayout) {
    const std::string resources = (root / "Ballance.app" / "Contents" / "Resources").string() + "/";
    const std::string user = (root / "Support" / "Ballance").string() + "/";
    CGameConfig config;
    config.SetRuntimeBasePath(resources.c_str());
    userlayout::Apply(config, resources.c_str(), user.c_str());

    XString path;
    ASSERT_TRUE(config.ResolvePath(eConfigPath, path));
    EXPECT_EQ(fs::path(path.CStr()), fs::path(user) / "Player.ini");
    ASSERT_TRUE(config.ResolvePath(eLogPath, path));
    EXPECT_EQ(fs::path(path.CStr()), fs::path(user) / "Player.log");
    ASSERT_TRUE(config.ResolvePath(eDataPath, path));
    EXPECT_EQ(fs::path(utils::WithoutTrailingPathSeparator(path.CStr()).CStr()), fs::path(user) / "Game");
    ASSERT_TRUE(config.ResolvePath(eBitmapPath, path));
    EXPECT_EQ(fs::path(utils::WithoutTrailingPathSeparator(path.CStr()).CStr()), fs::path(user) / "Game" / "Textures");
    ASSERT_TRUE(config.ResolvePath(eBuildingBlockPath, path));
    EXPECT_EQ(fs::path(utils::WithoutTrailingPathSeparator(path.CStr()).CStr()), fs::path(resources) / "BuildingBlocks");
}

TEST_F(GameDataTest, SeedsUserConfigOnce) {
    const fs::path resources = root / "Resources";
    const fs::path user = root / "User";
    Write(resources / "Player.ini", "[Graphics]\nWidth = 1024\n");
    fs::create_directories(user);

    const std::string config = (user / "Player.ini").string();
    ASSERT_TRUE(userlayout::SeedConfig(resources.string().c_str(), config.c_str()));
    EXPECT_EQ(Read(user / "Player.ini"), "[Graphics]\nWidth = 1024\n");

    Write(user / "Player.ini", "[Graphics]\nWidth = 800\n");
    ASSERT_TRUE(userlayout::SeedConfig(resources.string().c_str(), config.c_str()));
    EXPECT_EQ(Read(user / "Player.ini"), "[Graphics]\nWidth = 800\n");
}

#if defined(__APPLE__)
TEST_F(GameDataTest, DetectsAppBundleWithoutGameData) {
    const fs::path contents = root / "Ballance.app" / "Contents";
    fs::create_directories(contents / "MacOS");
    fs::create_directories(contents / "Resources");
    const std::string resources = (contents / "Resources").string() + "/";
    EXPECT_TRUE(userlayout::IsBundleWithoutGameData(resources.c_str()));

    // A private build that embeds the game data keeps its in-bundle layout.
    Write(contents / "Resources" / "base.cmo", "cmo");
    EXPECT_FALSE(userlayout::IsBundleWithoutGameData(resources.c_str()));

    // A plain folder package is not a bundle.
    fs::create_directories(root / "Ballance" / "Bin");
    EXPECT_FALSE(userlayout::IsBundleWithoutGameData((root / "Ballance" / "Bin").string().c_str()));
}
#endif
