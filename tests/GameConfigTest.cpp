#include "XText.h"
#include "XPathText.h"
#include <gtest/gtest.h>
#include <fstream>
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
// The separator of the default paths.
#if defined(_WIN32)
#define TEST_SEPARATOR "\\"
#else
#define TEST_SEPARATOR "/"
#endif

#include "GameConfig.h"
#include "IniFile.h"
#include "Utils.h"


static std::filesystem::path NativeFilesystemPath(const std::filesystem::path &path) {
#if defined(_WIN32)
    const std::filesystem::path absolute = std::filesystem::absolute(path);
    const wchar_t *native = absolute.c_str();
    if (wcsncmp(native, L"\\\\?\\", 4) != 0)
        return std::filesystem::path(L"\\\\?\\").concat(native);
#endif
    return path;
}

class ScopedCurrentDirectory {
public:
    explicit ScopedCurrentDirectory(const std::filesystem::path& path)
        : m_Previous(std::filesystem::current_path()) {
        std::filesystem::current_path(NativeFilesystemPath(path));
    }

    ~ScopedCurrentDirectory() {
        std::filesystem::current_path(m_Previous);
    }

private:
    std::filesystem::path m_Previous;
};

class GameConfigTest : public ::testing::Test {
protected:
    void SetUp() override {
        testDir = std::filesystem::temp_directory_path() / ("gameconfig_test-" + XNumberText(SDL_GetTicksNS())).CStr();
        std::filesystem::create_directories(testDir);
        testIniPath = testDir / "test_config.ini";
    }

    void TearDown() override {
        std::filesystem::remove_all(NativeFilesystemPath(testDir));
    }

    void CreateTestIni(const XText& content) {
        std::ofstream file(testIniPath);
        file << content;
        file.close();
    }

    XText ReadFile(const std::filesystem::path& path) {
        std::ifstream file(path);
        XText content((std::istreambuf_iterator<char>(file)),
                           std::istreambuf_iterator<char>());
        return content;
    }

    std::filesystem::path testDir;
    std::filesystem::path testIniPath;
};

// Test default constructor initialization
TEST_F(GameConfigTest, DefaultConstructor) {
    CGameConfig config;
    
    // Test auto-generated defaults from GAMECONFIG_FIELDS
    EXPECT_EQ(config.logMode, 1);
    EXPECT_FALSE(config.verbose);
    EXPECT_FALSE(config.manualSetup);
    EXPECT_EQ(config.driver, 0);
    EXPECT_STREQ(config.rasterizer.CStr(), PLAYER_DEFAULT_RASTERIZER);
    EXPECT_EQ(config.bpp, PLAYER_DEFAULT_BPP);
    EXPECT_EQ(config.width, PLAYER_DEFAULT_WIDTH);
    EXPECT_EQ(config.height, PLAYER_DEFAULT_HEIGHT);
    EXPECT_EQ(config.posX, 2147483647);
    EXPECT_EQ(config.posY, 2147483647);
    EXPECT_EQ(config.langId, 1);
    EXPECT_FALSE(config.fullscreen);
    EXPECT_FALSE(config.widescreen);
    EXPECT_FALSE(config.childWindowRendering);
    EXPECT_FALSE(config.borderless);
    EXPECT_FALSE(config.clipCursor);
    EXPECT_FALSE(config.alwaysHandleInput);
    EXPECT_FALSE(config.skipOpening);
    EXPECT_TRUE(config.applyHotfix);
    EXPECT_TRUE(config.fixLifeHud);
    EXPECT_FALSE(config.unlockFramerate);
    EXPECT_FALSE(config.unlockWidescreen);
    EXPECT_FALSE(config.unlockHighResolution);
    
    // Test non-INI members
    EXPECT_EQ(config.screenMode, -1);
    EXPECT_FALSE(config.debug);
    EXPECT_FALSE(config.rookie);
}

// Test assignment operator
TEST_F(GameConfigTest, AssignmentOperator) {
    CGameConfig config1;
    CGameConfig config2;
    
    // Modify config1
    config1.verbose = true;
    config1.driver = 5;
    config1.width = 1920;
    config1.height = 1080;
    config1.fullscreen = true;
    config1.screenMode = 2;
    config1.debug = true;
    config1.SetPath(eConfigPath, "custom_config.ini");
    
    // Test assignment
    config2 = config1;
    
    EXPECT_TRUE(config2.verbose);
    EXPECT_EQ(config2.driver, 5);
    EXPECT_EQ(config2.width, 1920);
    EXPECT_EQ(config2.height, 1080);
    EXPECT_TRUE(config2.fullscreen);
    EXPECT_EQ(config2.screenMode, 2);
    EXPECT_TRUE(config2.debug);
    EXPECT_STREQ(config2.GetPath(eConfigPath), "custom_config.ini");
    
    // Test self-assignment
    config1 = config1;
    EXPECT_TRUE(config1.verbose);
    EXPECT_EQ(config1.driver, 5);
}

// Test path management
TEST_F(GameConfigTest, PathManagement) {
    CGameConfig config;
    
    // Test initial state
    EXPECT_TRUE(config.HasPath(eConfigPath));
    EXPECT_STREQ(config.GetPath(eConfigPath), "Player.ini");
    
    // Test setting custom path
    config.SetPath(eConfigPath, "custom.ini");
    EXPECT_STREQ(config.GetPath(eConfigPath), "custom.ini");
    
    // Test invalid category
    EXPECT_FALSE(config.HasPath(static_cast<PathCategory>(-1)));
    EXPECT_EQ(config.GetPath(static_cast<PathCategory>(-1)), nullptr);
    
    config.SetPath(static_cast<PathCategory>(-1), "invalid");
    EXPECT_EQ(config.GetPath(static_cast<PathCategory>(-1)), nullptr);
    
    // Test reset specific path
    EXPECT_TRUE(config.ResetPath(eConfigPath));
    EXPECT_STREQ(config.GetPath(eConfigPath), "Player.ini");
    
    // Test reset all paths
    config.SetPath(eConfigPath, "custom.ini");
    EXPECT_TRUE(config.ResetPath());
    EXPECT_STREQ(config.GetPath(eConfigPath), "Player.ini");
}

TEST_F(GameConfigTest, EnsureConfigPathNormalizesStoredRelativePath) {
    std::filesystem::path otherDir = testDir / "other";
    std::filesystem::create_directories(otherDir);

    bool ensured = false;
    {
        ScopedCurrentDirectory scopedDir(otherDir);

        CGameConfig config;
        config.SetRuntimeBasePath(XPathText(testDir).CStr());
        config.SetPath(eConfigPath, XPathText(testIniPath.filename()).CStr());
        ensured = config.EnsureConfigPath();

        EXPECT_EQ(std::filesystem::path(config.GetPath(eConfigPath)), std::filesystem::absolute(testIniPath));
    }
    ASSERT_TRUE(ensured);
}

TEST_F(GameConfigTest, ResolvePathUsesRuntimeBaseInsteadOfCurrentDirectory) {
    std::filesystem::path runtimeBase = testDir / "runtime";
    std::filesystem::path otherDir = testDir / "other";
    std::filesystem::create_directories(runtimeBase);
    std::filesystem::create_directories(otherDir);

    {
        ScopedCurrentDirectory scopedDir(otherDir);

        CGameConfig config;
        config.SetRuntimeBasePath(XPathText(runtimeBase).CStr());
        config.SetPath(eLogPath, "Logs/Player.log");

        XString resolved;
        ASSERT_TRUE(config.ResolvePath(eLogPath, resolved));
        EXPECT_EQ(std::filesystem::path(resolved.CStr()), runtimeBase / "Logs/Player.log");
    }
}

TEST_F(GameConfigTest, StringFileDirectoryHandlesLongMixedSeparatorPaths) {
    XText longDir = "C:\\Ballance Runtime/Level Assets";
    while (longDir.Size() <= static_cast<size_t>(MAX_PATH) + 32)
        longDir += "\\segment with spaces";

    const XText filePath = longDir + "/level file.nmo";

    XString directory = utils::GetFileDirectory(filePath.CStr(), false);
    XString directoryWithSeparator = utils::GetFileDirectory(filePath.CStr(), true);
    EXPECT_EQ(XText(directory.CStr()), longDir);
    EXPECT_EQ(XText(directoryWithSeparator.CStr()), longDir + "/");
    EXPECT_GT(static_cast<size_t>(directoryWithSeparator.Length()), static_cast<size_t>(MAX_PATH));
}

TEST_F(GameConfigTest, PathUtilitiesKeepRootSeparators) {
#if defined(_WIN32)
    EXPECT_TRUE(utils::IsAbsolutePath("C:\\"));
    EXPECT_TRUE(utils::IsAbsolutePath("C:/test/path"));
    EXPECT_TRUE(utils::IsAbsolutePath("\\\\server\\share\\file.txt"));
    EXPECT_FALSE(utils::IsAbsolutePath("C:"));
    EXPECT_FALSE(utils::IsAbsolutePath("C:relative"));
    EXPECT_FALSE(utils::IsAbsolutePath("\\rooted\\on\\current\\drive"));
    EXPECT_FALSE(utils::IsAbsolutePath("\\\\"));

    EXPECT_STREQ(utils::WithoutTrailingPathSeparator("C:\\").CStr(), "C:\\");
    EXPECT_STREQ(utils::WithTrailingPathSeparator("C:\\").CStr(), "C:\\");
    EXPECT_STREQ(utils::WithoutTrailingPathSeparator("C:\\base\\").CStr(), "C:\\base");
    EXPECT_STREQ(utils::JoinPath("C:\\", "subdir").CStr(), "C:\\subdir");
    EXPECT_STREQ(utils::ResolvePathAgainstBase("C:\\base", "C:\\", false).CStr(), "C:\\");
#else
    EXPECT_TRUE(utils::IsAbsolutePath("/"));
    EXPECT_FALSE(utils::IsAbsolutePath("relative"));

    EXPECT_STREQ(utils::WithoutTrailingPathSeparator("/").CStr(), "/");
    EXPECT_STREQ(utils::WithTrailingPathSeparator("/").CStr(), "/");
    EXPECT_STREQ(utils::WithoutTrailingPathSeparator("/base/").CStr(), "/base");
    EXPECT_STREQ(utils::JoinPath("/", "subdir").CStr(), "/subdir");
    EXPECT_STREQ(utils::ResolvePathAgainstBase("/base", "/", false).CStr(), "/");
#endif
}

TEST_F(GameConfigTest, GetAbsolutePathFailsWithoutTruncating) {
    std::filesystem::path absolute = testDir / "a file with a long enough name.ini";
    char small[8] = {'x', 'x', 'x', 'x', 'x', 'x', 'x', 'x'};

    EXPECT_FALSE(utils::GetAbsolutePath(small, sizeof(small), XPathText(absolute).CStr()));
    EXPECT_STREQ(small, "");
    EXPECT_FALSE(utils::GetAbsolutePath(small, sizeof(small), "relative\\path"));
    EXPECT_STREQ(small, "");
    EXPECT_FALSE(utils::GetAbsolutePath(small, 0, "relative"));
}

TEST_F(GameConfigTest, GetAbsolutePathUsesLongCurrentDirectory) {
    std::filesystem::path longDir = testDir / "runtime cwd";
    while (XPathText(longDir).Size() <= static_cast<size_t>(MAX_PATH) + 32)
        longDir /= "segment with spaces";

    std::error_code error;
    std::filesystem::create_directories(NativeFilesystemPath(longDir), error);
    ASSERT_FALSE(error) << "Failed to prepare long current directory: " << XErrorText(error);

    char resolved[4096] = {0};
    {
        ScopedCurrentDirectory scopedDir(longDir);
        ASSERT_TRUE(utils::GetAbsolutePath(resolved, sizeof(resolved), "relative file.txt", false));
    }

    // The current directory resolves symbolic links, as /var on macOS.
    EXPECT_EQ(std::filesystem::weakly_canonical(std::filesystem::path(resolved)), std::filesystem::weakly_canonical(longDir / "relative file.txt"));
    EXPECT_GT(strlen(resolved), static_cast<size_t>(MAX_PATH));
}

// Test loading from INI file
TEST_F(GameConfigTest, LoadFromIni) {
    XText iniContent = R"(
[Startup]
LogMode=0
Verbose=1
ManualSetup=1

[Graphics]
Driver=2
BitsPerPixel=32
Width=1920
Height=1080
FullScreen=1

[Window]
X=100
Y=200
Borderless=1
ClipCursor=1

[Game]
Language=2
SkipOpening=1
UnlockFramerate=1
)";
    
    CreateTestIni(iniContent);
    
    CGameConfig config;
    config.LoadFromIni(XPathText(testIniPath).CStr());
    
    // Verify loaded values
    EXPECT_EQ(config.logMode, 0);
    EXPECT_TRUE(config.verbose);
    EXPECT_TRUE(config.manualSetup);
    EXPECT_EQ(config.driver, 2);
    EXPECT_EQ(config.bpp, 32);
    EXPECT_EQ(config.width, 1920);
    EXPECT_EQ(config.height, 1080);
    EXPECT_TRUE(config.fullscreen);
    EXPECT_EQ(config.posX, 100);
    EXPECT_EQ(config.posY, 200);
    EXPECT_TRUE(config.borderless);
    EXPECT_TRUE(config.clipCursor);
    EXPECT_EQ(config.langId, 2);
    EXPECT_TRUE(config.skipOpening);
    EXPECT_TRUE(config.unlockFramerate);
    
    EXPECT_EQ(config.driver, 2); // This was set
}

// Test loading with empty/null filename
TEST_F(GameConfigTest, LoadFromIniEdgeCases) {
    CGameConfig config;
    
    // Test null filename
    config.LoadFromIni(nullptr);
    EXPECT_EQ(config.driver, 0); // Should remain default
    
    // Test empty filename without config path set
    config.LoadFromIni("");
    EXPECT_EQ(config.driver, 0); // Should remain default
    
    // Test empty filename with config path set
    CreateTestIni("[Graphics]\nDriver=5\n");
    config.SetPath(eConfigPath, XPathText(testIniPath).CStr());
    config.LoadFromIni("");
    EXPECT_EQ(config.driver, 5); // Should load from config path
    
    // Test non-existent file
    config.LoadFromIni("non_existent_file.ini");
    EXPECT_EQ(config.driver, 5); // Should remain unchanged
}

TEST_F(GameConfigTest, MalformedIntegerValuesKeepDefaults) {
    CreateTestIni("[Graphics]\nWidth=1600abc\nHeight=abc900\nwidth1600\n");

    CGameConfig config;
    config.LoadFromIni(XPathText(testIniPath).CStr());

    EXPECT_EQ(config.width, PLAYER_DEFAULT_WIDTH);
    EXPECT_EQ(config.height, PLAYER_DEFAULT_HEIGHT);
}

TEST_F(GameConfigTest, MalformedBooleanValuesKeepDefaults) {
    CreateTestIni("[Graphics]\nFullScreen=abc\n[Window]\nClipCursor=1x\n");

    CGameConfig config;
    config.LoadFromIni(XPathText(testIniPath).CStr());

    EXPECT_FALSE(config.fullscreen);
    EXPECT_FALSE(config.clipCursor);
}

TEST_F(GameConfigTest, IniFileBackendRoundTripsTypedValues) {
    ASSERT_TRUE(utils::IniSetString("Startup", "PlayerName", "Ballance", XPathText(testIniPath).CStr()));
    ASSERT_TRUE(utils::IniSetInteger("Graphics", "Width", 1280, XPathText(testIniPath).CStr()));
    ASSERT_TRUE(utils::IniSetBoolean("Graphics", "FullScreen", true, XPathText(testIniPath).CStr()));

    char playerName[64] = {};
    int width = 0;
    bool fullscreen = false;

    EXPECT_TRUE(utils::IniGetString("Startup", "PlayerName", playerName, sizeof(playerName), XPathText(testIniPath).CStr()));
    EXPECT_STREQ(playerName, "Ballance");
    EXPECT_TRUE(utils::IniGetInteger("Graphics", "Width", width, XPathText(testIniPath).CStr()));
    EXPECT_EQ(width, 1280);
    EXPECT_TRUE(utils::IniGetBoolean("Graphics", "FullScreen", fullscreen, XPathText(testIniPath).CStr()));
    EXPECT_TRUE(fullscreen);
}

TEST_F(GameConfigTest, IniFileBackendPreservesCommentsAndUpdatesExistingKey) {
    CreateTestIni(
        "; leading comment\n"
        "\n"
        "[Graphics]\n"
        "# width comment\n"
        "Width = 800 ; inline width\n"
        "Height = 600\n"
        "\n"
        "[Game]\n"
        "Language = 1\n");

    ASSERT_TRUE(utils::IniSetInteger("Graphics", "Width", 1024, XPathText(testIniPath).CStr()));

    XText content = ReadFile(testIniPath);
    EXPECT_NE(content.Find("; leading comment"), XText::NPos);
    EXPECT_NE(content.Find("# width comment"), XText::NPos);
    EXPECT_NE(content.Find("Height = 600"), XText::NPos);
    EXPECT_NE(content.Find("[Game]"), XText::NPos);
    EXPECT_EQ(content.Find("Width", content.Find("Width") + 1), XText::NPos);

    int width = 0;
    EXPECT_TRUE(utils::IniGetInteger("Graphics", "Width", width, XPathText(testIniPath).CStr()));
    EXPECT_EQ(width, 1024);
}

TEST_F(GameConfigTest, IniFileBackendUsesFirstDuplicateSection) {
    CreateTestIni(
        "[Graphics]\n"
        "Width = 800\n"
        "\n"
        "[Graphics]\n"
        "Width = 1024\n");

    int width = 0;
    ASSERT_TRUE(utils::IniGetInteger("Graphics", "Width", width, XPathText(testIniPath).CStr()));
    EXPECT_EQ(width, 800);

    ASSERT_TRUE(utils::IniSetInteger("Graphics", "Width", 1280, XPathText(testIniPath).CStr()));

    XText content = ReadFile(testIniPath);
    EXPECT_NE(content.Find("Width = 1280"), XText::NPos);
    EXPECT_NE(content.Find("Width = 1024"), XText::NPos);

    width = 0;
    ASSERT_TRUE(utils::IniGetInteger("Graphics", "Width", width, XPathText(testIniPath).CStr()));
    EXPECT_EQ(width, 1280);
}

TEST_F(GameConfigTest, IniFileBackendStripsInlineCommentsWhenReading) {
    CreateTestIni("[Startup]\nPlayerName = Ballance ; inline comment\n");

    char value[64] = {};
    ASSERT_TRUE(utils::IniGetString("Startup", "PlayerName", value, sizeof(value), XPathText(testIniPath).CStr()));
    EXPECT_STREQ(value, "Ballance");
}

TEST_F(GameConfigTest, IniFileBackendKeepsUtf8ValuesAsBytes) {
    const char *utf8Value = "\xE5\xB9\xB3\xE8\xA1\xA1\xE7\x90\x83";

    ASSERT_TRUE(utils::IniSetString("Startup", "PlayerName", utf8Value, XPathText(testIniPath).CStr()));

    char value[64] = {};
    ASSERT_TRUE(utils::IniGetString("Startup", "PlayerName", value, sizeof(value), XPathText(testIniPath).CStr()));
    EXPECT_STREQ(value, utf8Value);
}

TEST_F(GameConfigTest, IniFileParsesAndWritesThroughVxMathStrings) {
    IniFile ini;
    ASSERT_TRUE(ini.ParseFromString(
        "; leading comment\n"
        "[Graphics]\n"
        "Width = 800 ; inline width\n"
        "Height = 600\n"));

    EXPECT_STREQ(ini.GetValue("graphics", "width").CStr(), "800");
    ASSERT_TRUE(ini.SetValue("GRAPHICS", "Width", "1280"));

    XString content = ini.WriteToString();
    XText text = content.CStr();
    EXPECT_NE(text.Find("; leading comment"), XText::NPos);
    EXPECT_NE(text.Find("Width = 1280 ; inline width"), XText::NPos);
    EXPECT_NE(text.Find("Height = 600"), XText::NPos);
}

// Test saving to INI file
TEST_F(GameConfigTest, SaveToIni) {
    CGameConfig config;
    
    // Set some values
    config.logMode = 0;
    config.verbose = true;
    config.driver = 3;
    config.width = 1600;
    config.height = 900;
    config.fullscreen = true;
    config.posX = 50;
    config.posY = 75;
    config.langId = 3;
    config.borderless = true;
    config.unlockWidescreen = true;
    config.widescreen = true;
    config.fixLifeHud = false;
    config.debug = true;
    config.rookie = true;
    
    config.SaveToIni(XPathText(testIniPath).CStr());
    
    // Verify file was created and contains expected content
    EXPECT_TRUE(std::filesystem::exists(testIniPath));
    
    XText content = ReadFile(testIniPath);
    
    // Check for presence of saved values (exact format depends on utils::IniSet* implementation)
    EXPECT_NE(content.Find("LogMode"), XText::NPos);
    EXPECT_NE(content.Find("Verbose"), XText::NPos);
    EXPECT_NE(content.Find("Driver"), XText::NPos);
    EXPECT_NE(content.Find("Width"), XText::NPos);
    // Test loading back the saved file
    CGameConfig config2;
    config2.LoadFromIni(XPathText(testIniPath).CStr());
    
    EXPECT_EQ(config2.logMode, 0);
    EXPECT_TRUE(config2.verbose);
    EXPECT_EQ(config2.driver, 3);
    EXPECT_EQ(config2.width, 1600);
    EXPECT_EQ(config2.height, 900);
    EXPECT_TRUE(config2.fullscreen);
    EXPECT_EQ(config2.posX, 50);
    EXPECT_EQ(config2.posY, 75);
    EXPECT_EQ(config2.langId, 3);
    EXPECT_TRUE(config2.borderless);
    EXPECT_TRUE(config2.unlockWidescreen);
    EXPECT_TRUE(config2.widescreen);
    EXPECT_FALSE(config2.fixLifeHud);
    EXPECT_TRUE(config2.debug);
    EXPECT_TRUE(config2.rookie);
}

TEST_F(GameConfigTest, SaveToIniReportsWriteFailure) {
    CGameConfig config;

    EXPECT_FALSE(config.SaveToIni(XPathText(testDir).CStr()));
}

// Test external change merging
TEST_F(GameConfigTest, ExternalChangeMerging) {
    // Create initial INI
    CreateTestIni("[Graphics]\nDriver=1\nWidth=800\n[Game]\nLanguage=1\n");
    
    CGameConfig config;
    config.LoadFromIni(XPathText(testIniPath).CStr());
    
    EXPECT_EQ(config.driver, 1);
    EXPECT_EQ(config.width, 800);
    EXPECT_EQ(config.langId, 1);
    
    // Simulate external modification of the file
    SDL_Delay(10);
    CreateTestIni("[Graphics]\nDriver=2\nWidth=1024\n[Game]\nLanguage=2\n");
    
    // Change some values in memory
    config.driver = 5; // This should not be overridden (we changed it)
    config.height = 768; // This wasn't in external change, should remain
    
    // Save should trigger merge
    config.SaveToIni(XPathText(testIniPath).CStr());
    
    // Values we didn't change should be updated from external file
    EXPECT_EQ(config.width, 1024); // Should be updated from external
    EXPECT_EQ(config.langId, 2);   // Should be updated from external
    
    // Values we changed should remain our values
    EXPECT_EQ(config.driver, 5);   // Should keep our change
    EXPECT_EQ(config.height, 768); // Should keep our change
}

// Test external change merging for keys that were missing from the loaded INI
TEST_F(GameConfigTest, MissingLoadedKeysKeepInMemoryChangesWhenExternallyAdded) {
    CreateTestIni("[Graphics]\nDriver=1\n");

    CGameConfig config;
    config.LoadFromIni(XPathText(testIniPath).CStr());

    EXPECT_EQ(config.driver, 1);
    EXPECT_EQ(config.width, PLAYER_DEFAULT_WIDTH);

    SDL_Delay(10);
    CreateTestIni("[Graphics]\nDriver=2\nWidth=1024\n");

    config.width = 1280;

    config.SaveToIni(XPathText(testIniPath).CStr());

    EXPECT_EQ(config.driver, 2);
    EXPECT_EQ(config.width, 1280);

    CGameConfig savedConfig;
    savedConfig.LoadFromIni(XPathText(testIniPath).CStr());
    EXPECT_EQ(savedConfig.driver, 2);
    EXPECT_EQ(savedConfig.width, 1280);
}

TEST_F(GameConfigTest, SaveAfterLoadUsesResolvedConfigPathWhenCurrentDirectoryChanges) {
    CreateTestIni("[Graphics]\nWidth=640\nHeight=480\n");
    std::filesystem::path otherDir = testDir / "other";
    std::filesystem::create_directories(otherDir);

    CGameConfig config;
    config.SetRuntimeBasePath(XPathText(testDir).CStr());
    config.SetPath(eConfigPath, XPathText(testIniPath.filename()).CStr());
    config.LoadFromIni();

    bool saved = false;
    {
        ScopedCurrentDirectory scopedDir(otherDir);
        config.width = 1280;
        saved = config.SaveToIni();
    }

    EXPECT_TRUE(saved);

    CGameConfig savedConfig;
    savedConfig.LoadFromIni(XPathText(testIniPath).CStr());
    EXPECT_EQ(savedConfig.width, 1280);
    EXPECT_FALSE(std::filesystem::exists(otherDir / testIniPath.filename()));
}

TEST_F(GameConfigTest, ExplicitLoadUsingStoredConfigPathResolvesPathForLaterWrites) {
    CreateTestIni("[Graphics]\nWidth=640\nHeight=480\n");
    std::filesystem::path otherDir = testDir / "other";
    std::filesystem::create_directories(otherDir);

    CGameConfig config;
    config.SetRuntimeBasePath(XPathText(testDir).CStr());
    config.SetPath(eConfigPath, XPathText(testIniPath.filename()).CStr());
    config.LoadFromIni(config.GetPath(eConfigPath));

    bool saved = false;
    {
        ScopedCurrentDirectory scopedDir(otherDir);
        config.width = 1440;
        saved = config.SaveToIni();
    }

    ASSERT_TRUE(saved);
    EXPECT_EQ(std::filesystem::path(config.GetPath(eConfigPath)), std::filesystem::absolute(testIniPath));

    CGameConfig savedConfig;
    savedConfig.LoadFromIni(XPathText(testIniPath).CStr());
    EXPECT_EQ(savedConfig.width, 1440);
    EXPECT_FALSE(std::filesystem::exists(otherDir / testIniPath.filename()));
}

TEST_F(GameConfigTest, ExplicitLoadPathBecomesDefaultSavePath) {
    CreateTestIni("[Graphics]\nWidth=640\nHeight=480\n");
    std::filesystem::path otherIniPath = testDir / "other.ini";

    CGameConfig config;
    config.SetPath(eConfigPath, XPathText(otherIniPath).CStr());
    config.LoadFromIni(XPathText(testIniPath).CStr());

    config.width = 1600;
    bool saved = config.SaveToIni();

    ASSERT_TRUE(saved);
    EXPECT_EQ(std::filesystem::path(config.GetPath(eConfigPath)), std::filesystem::absolute(testIniPath));

    CGameConfig savedConfig;
    savedConfig.LoadFromIni(XPathText(testIniPath).CStr());
    EXPECT_EQ(savedConfig.width, 1600);
    EXPECT_FALSE(std::filesystem::exists(otherIniPath));
}

// Test relative vs absolute paths
TEST_F(GameConfigTest, PathHandling) {
    CGameConfig config;
    
    // Test relative path (should be converted to absolute)
    config.LoadFromIni("relative_config.ini");
    
    // Test absolute path
    config.LoadFromIni(XPathText(testIniPath).CStr());
    
    // The actual behavior depends on utils::IsAbsolutePath and the current directory
    // This test mainly ensures no crashes occur with different path formats
}

// Test snapshot functionality
TEST_F(GameConfigTest, SnapshotManagement) {
    CGameConfig config;
    
    // Load from INI to create snapshots
    CreateTestIni("[Graphics]\nDriver=2\nWidth=1024\n");
    config.LoadFromIni(XPathText(testIniPath).CStr());
    
    EXPECT_EQ(config.driver, 2);
    EXPECT_EQ(config.width, 1024);
    
    // Modify external file
    SDL_Delay(10);
    CreateTestIni("[Graphics]\nDriver=3\nWidth=1280\n");
    
    // Change one value in memory, leave other unchanged
    config.driver = 10;
    // config.width remains 1024
    
    // Save should merge external changes for unchanged values
    config.SaveToIni(XPathText(testIniPath).CStr());
    
    // The width should be updated from external file since we didn't change it
    // The driver should remain our value since we changed it
    EXPECT_EQ(config.driver, 10);
    EXPECT_EQ(config.width, 1280);
}

// Test all configuration field types
TEST_F(GameConfigTest, AllFieldTypes) {
    XText iniContent = R"(
[Startup]
LogMode=1
Verbose=1

[Graphics]
Driver=1
BitsPerPixel=16
FullScreen=1
)";
    
    CreateTestIni(iniContent);
    
    CGameConfig config;
    config.LoadFromIni(XPathText(testIniPath).CStr());
    
    // Test that all field types are handled correctly
    EXPECT_EQ(config.logMode, 1);        // X_INT
    EXPECT_TRUE(config.verbose);         // X_BOOL
    EXPECT_EQ(config.driver, 1);         // X_INT
    EXPECT_EQ(config.bpp, 16);          // X_INT
    EXPECT_TRUE(config.fullscreen);      // X_BOOL
}

// Test empty INI file
TEST_F(GameConfigTest, EmptyIniFile) {
    CreateTestIni("");
    
    CGameConfig config;
    config.LoadFromIni(XPathText(testIniPath).CStr());
    
    // All values should remain at defaults
    EXPECT_EQ(config.logMode, 1);
    EXPECT_FALSE(config.verbose);
    EXPECT_EQ(config.driver, 0);
    EXPECT_EQ(config.width, PLAYER_DEFAULT_WIDTH);
}

// Test malformed INI file
TEST_F(GameConfigTest, MalformedIniFile) {
    CreateTestIni("This is not a valid INI file\n[Graphics\nDriver=invalid\n");
    
    CGameConfig config;
    // Should not crash
    config.LoadFromIni(XPathText(testIniPath).CStr());
    
    // Values should remain at defaults
    EXPECT_EQ(config.driver, 0);
}

// Performance test for large number of operations
TEST_F(GameConfigTest, PerformanceTest) {
    XText iniContent = R"(
[Startup]
LogMode=1
Verbose=1
ManualSetup=0

[Graphics]
Driver=2
BitsPerPixel=32
Width=1920
Height=1080
FullScreen=1
)";
    
    CreateTestIni(iniContent);
    
    const Uint64 start = SDL_GetTicks();
    
    // Perform many load/save operations
    for (int i = 0; i < 100; ++i) {
        CGameConfig config;
        config.LoadFromIni(XPathText(testIniPath).CStr());
        
        config.driver = i % 5;
        config.width = 800 + (i % 400);
        
        XText tempPath = XPathText(testDir) + "\\" + ("temp_" + XNumberText(i) + ".ini");
        config.SaveToIni(tempPath.CStr());
    }
    
    const Uint64 duration = SDL_GetTicks() - start;
    
    // Should complete within reasonable time (adjust threshold as needed)
    // INI operations are disk-heavy on Windows and this debug target now does
    // additional snapshot work for merge-safe saves.
    EXPECT_LT(duration, 60000u); // Less than 60 seconds for 100 operations
}

TEST_F(GameConfigTest, FlatLayoutUsesExecutableDirectoryAsRootPath) {
    std::filesystem::path runtimeBase = testDir / "flat_root";
    std::filesystem::path otherDir = testDir / "other";
    std::filesystem::path cmoFile = runtimeBase / "base.cmo";
    std::filesystem::create_directories(runtimeBase);
    std::filesystem::create_directories(otherDir);
    std::ofstream(cmoFile).close();

    {
        ScopedCurrentDirectory scopedDir(otherDir);
        CGameConfig config;
        config.SetRuntimeBasePath(XPathText(runtimeBase).CStr());

        EXPECT_STREQ(config.GetPath(eRootPath), "." TEST_SEPARATOR);
        EXPECT_STREQ(config.GetPath(eDataPath), "." TEST_SEPARATOR);
        EXPECT_STREQ(config.GetPath(eConfigPath), "Player.ini");
        EXPECT_STREQ(config.GetPath(eLogPath), "Player.log");
        EXPECT_STREQ(config.GetPath(eCmoPath), "base.cmo");
    }

    std::filesystem::remove_all(runtimeBase);
}

TEST_F(GameConfigTest, DefaultLayoutUsesParentDirectoryAsRootPath) {
    std::filesystem::path runtimeBase = testDir / "parent_root";
    std::filesystem::path otherDir = testDir / "other";
    std::filesystem::create_directories(runtimeBase);
    std::filesystem::create_directories(otherDir);

    {
        ScopedCurrentDirectory scopedDir(otherDir);
        CGameConfig config;
        config.SetRuntimeBasePath(XPathText(runtimeBase).CStr());

        EXPECT_STREQ(config.GetPath(eRootPath), ".." TEST_SEPARATOR);
        EXPECT_STREQ(config.GetPath(eDataPath), ".." TEST_SEPARATOR);
        EXPECT_STREQ(config.GetPath(eConfigPath), "Player.ini");
        EXPECT_STREQ(config.GetPath(eLogPath), "Player.log");
        EXPECT_STREQ(config.GetPath(eCmoPath), "base.cmo");
    }

    std::filesystem::remove_all(runtimeBase);
}

// Test X-macro expansion correctness
TEST_F(GameConfigTest, XMacroExpansion) {
    // This test verifies that the X-macro expansion works correctly
    // by testing that all expected members exist and are accessible
    
    CGameConfig config;
    
    // Test that all members from GAMECONFIG_FIELDS are accessible
    // (This would fail to compile if the X-macro expansion was incorrect)
    
    // Test INT fields
    config.logMode = 1;
    config.driver = 2;
    config.bpp = 32;
    config.width = 1920;
    config.height = 1080;
    config.posX = 100;
    config.posY = 200;
    config.langId = 1;
    
    // Test BOOL fields
    config.verbose = true;
    config.manualSetup = false;
    config.fullscreen = true;
    config.childWindowRendering = true;
    config.borderless = false;
    config.clipCursor = true;
    config.alwaysHandleInput = false;
    config.skipOpening = true;
    config.applyHotfix = false;
    config.unlockFramerate = true;
    config.unlockWidescreen = false;
    config.unlockHighResolution = true;
    EXPECT_EQ(config.logMode, 1);
    EXPECT_EQ(config.driver, 2);
    EXPECT_EQ(config.bpp, 32);
    EXPECT_EQ(config.width, 1920);
    EXPECT_EQ(config.height, 1080);
    EXPECT_EQ(config.posX, 100);
    EXPECT_EQ(config.posY, 200);
    EXPECT_EQ(config.langId, 1);
    EXPECT_TRUE(config.verbose);
    EXPECT_FALSE(config.manualSetup);
    EXPECT_TRUE(config.fullscreen);
    EXPECT_TRUE(config.childWindowRendering);
    EXPECT_FALSE(config.borderless);
    EXPECT_TRUE(config.clipCursor);
    EXPECT_FALSE(config.alwaysHandleInput);
    EXPECT_TRUE(config.skipOpening);
    EXPECT_FALSE(config.applyHotfix);
    EXPECT_TRUE(config.unlockFramerate);
    EXPECT_FALSE(config.unlockWidescreen);
    EXPECT_TRUE(config.unlockHighResolution);
}

// Test memory footprint
TEST_F(GameConfigTest, MemoryFootprint) {
    // Test that the memory layout is reasonable
    CGameConfig config;
    
    // The size should be reasonable (not excessive due to X-macro expansion)
    size_t configSize = sizeof(CGameConfig);
    
    // Should be less than 10KB (adjust based on actual requirements)
    EXPECT_LT(configSize, 10240);
    
    // Should be at least the size of all the members
    size_t minimumSize = sizeof(int) * 10 + sizeof(bool) * 25;
    EXPECT_GE(configSize, minimumSize);
}

TEST_F(GameConfigTest, MissingSelectorsRetainBuildDefault) {
    CreateTestIni("[Graphics]\nWidth=800\n");
    CGameConfig config;
    config.LoadFromIni(XPathText(testIniPath).CStr());
    EXPECT_STREQ(config.rasterizer.CStr(), PLAYER_DEFAULT_RASTERIZER);
}

TEST_F(GameConfigTest, LegacyNumericSelectorOverridesBuildDefault) {
    CreateTestIni("[Graphics]\nDriver=0\n");
    CGameConfig config;
    config.LoadFromIni(XPathText(testIniPath).CStr());
    EXPECT_TRUE(config.rasterizer.IsEmpty());
    EXPECT_EQ(config.driver, 0);
    ASSERT_TRUE(config.SaveToIni(XPathText(testIniPath).CStr()));
    CGameConfig reloaded;
    reloaded.LoadFromIni(XPathText(testIniPath).CStr());
    EXPECT_TRUE(reloaded.rasterizer.IsEmpty());
}

TEST_F(GameConfigTest, NamedSelectorTakesPriorityOverLegacyDriver) {
    CreateTestIni("[Graphics]\nRasterizer=null\nDriver=0\n");
    CGameConfig config;
    config.LoadFromIni(XPathText(testIniPath).CStr());
    EXPECT_STREQ(config.rasterizer.CStr(), "null");
}

TEST_F(GameConfigTest, RetiredBgfxSelectionUsesDefaultRasterizer) {
    CreateTestIni("[Graphics]\nRasterizer=bgfx\n");
    CGameConfig config;
    config.LoadFromIni(XPathText(testIniPath).CStr());
    EXPECT_STREQ(config.rasterizer.CStr(), PLAYER_DEFAULT_RASTERIZER);
    ASSERT_TRUE(config.SaveToIni(XPathText(testIniPath).CStr()));
    CGameConfig reloaded;
    reloaded.LoadFromIni(XPathText(testIniPath).CStr());
    EXPECT_STREQ(reloaded.rasterizer.CStr(), PLAYER_DEFAULT_RASTERIZER);
}
