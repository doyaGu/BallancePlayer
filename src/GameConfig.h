#ifndef PLAYER_GAMECONFIG_H
#define PLAYER_GAMECONFIG_H

#include <PlayerBuildConfig.h>

#include "XString.h"

class CmdlineParser;

enum PathCategory
{
    eConfigPath = 0,
    eLogPath,
    eCmoPath,
    eRootPath,
    ePluginPath,
    eRenderEnginePath,
    eManagerPath,
    eBuildingBlockPath,
    eSoundPath,
    eBitmapPath,
    eDataPath,
    ePathCategoryCount
};

enum LogMode
{
    eLogAppend = 0,
    eLogOverwrite,
};

// Master list of all configuration fields.
// Format:
//   X_BOOL(section, key, member, default, cli_long, cli_short, cli_value)
//   X_INT(section, key, member, default, cli_long, cli_short)
//   X_STRING(section, key, member, default, cli_long, cli_short)
#define GAMECONFIG_FIELDS \
  X_INT  ("Startup",  "LogMode",                 logMode,                 1,                  0,                                      '\0') \
  X_BOOL ("Startup",  "Verbose",                 verbose,                 false,              "--verbose",                             '\0', true) \
  X_BOOL ("Startup",  "ManualSetup",             manualSetup,             false,              "--manual-setup",                        'm',  true) \
  X_STRING("Graphics", "Rasterizer",             rasterizer,              PLAYER_DEFAULT_RASTERIZER, "--rasterizer",                   '\0') \
  X_INT  ("Graphics", "Driver",                  driver,                  0,                  "--video-driver",                        'v') \
  X_INT  ("Graphics", "BitsPerPixel",            bpp,                     PLAYER_DEFAULT_BPP, "--bpp",                                 'b') \
  X_INT  ("Graphics", "Width",                   width,                   PLAYER_DEFAULT_WIDTH, "--width",                              'w') \
  X_INT  ("Graphics", "Height",                  height,                  PLAYER_DEFAULT_HEIGHT, "--height",                            'h') \
  X_INT  ("Window",   "X",                       posX,                    2147483647,         "--position-x",                          'x') \
  X_INT  ("Window",   "Y",                       posY,                    2147483647,         "--position-y",                          'y') \
  X_INT  ("Game",     "Language",                langId,                  1,                  "--lang",                                'l') \
  X_BOOL ("Graphics", "FullScreen",              fullscreen,              false,              "--fullscreen",                          'f',  true) \
  X_BOOL ("Graphics", "Widescreen",              widescreen,              false,              "--widescreen",                          '\0', true) \
  X_BOOL ("Window",   "ChildWindowRendering",    childWindowRendering,    false,              "--child-window-rendering",              'C',  true) \
  X_BOOL ("Window",   "Borderless",              borderless,              false,              "--borderless",                          'c',  true) \
  X_BOOL ("Window",   "ClipCursor",              clipCursor,              false,              "--clip-cursor",                         '\0', true) \
  X_BOOL ("Window",   "AlwaysHandleInput",       alwaysHandleInput,       false,              "--always-handle-input",                 '\0', true) \
  X_BOOL ("Game",     "SkipOpening",             skipOpening,             false,              "--skip-opening",                        '\0', true) \
  X_BOOL ("Game",     "ApplyHotfix",             applyHotfix,             true,               "--disable-hotfix",                      '\0', false) \
  X_BOOL ("Game",     "FixLifeHud",              fixLifeHud,              true,               "--disable-life-hud-fix",                '\0', false) \
  X_BOOL ("Game",     "UnlockFramerate",         unlockFramerate,         false,              "--unlock-framerate",                    'u',  true) \
  X_BOOL ("Game",     "UnlockWidescreen",        unlockWidescreen,        false,              "--unlock-widescreen",                   '\0', true) \
  X_BOOL ("Game",     "UnlockHighResolution",    unlockHighResolution,    false,              "--unlock-high-resolution",              '\0', true) \
  X_BOOL ("Game",     "Debug",                   debug,                   false,              "--debug",                               'd',  true) \
  X_BOOL ("Game",     "Rookie",                  rookie,                  false,              "--rookie",                              'r',  true)

#define GAMECONFIG_PATH_FIELDS \
  X_PATH(eConfigPath,          "Player.ini",        "--config",               false) \
  X_PATH(eLogPath,             "Player.log",        "--log",                  false) \
  X_PATH(eCmoPath,             "base.cmo",          "--cmo",                  false) \
  X_PATH(eRootPath,            "../",               "--root-path",            true) \
  X_PATH(ePluginPath,          "Plugins/",          "--plugin-path",          true) \
  X_PATH(eRenderEnginePath,    "RenderEngines/",    "--render-engine-path",   true) \
  X_PATH(eManagerPath,         "Managers/",         "--manager-path",         true) \
  X_PATH(eBuildingBlockPath,   "BuildingBlocks/",   "--building-block-path",  true) \
  X_PATH(eSoundPath,           "Sounds/",           "--sound-path",           true) \
  X_PATH(eBitmapPath,          "Textures/",         "--bitmap-path",          true) \
  X_PATH(eDataPath,            "",                  "--data-path",            true)

class CGameConfig
{
public:
    // ABI 1.0 exposes only bool and integer settings. Rasterizer stays in the INI/CLI.
    enum FieldIndex
    {
        #define X_BOOL(sec,key,member,def,cliLong,cliShort,cliValue) eField_##member,
        #define X_INT(sec,key,member,def,cliLong,cliShort)  eField_##member,
        #define X_STRING(...)
            GAMECONFIG_FIELDS
        #undef X_STRING
        #undef X_BOOL
        #undef X_INT
        eFieldCount
    };

    // Auto-generated data members from the master list
    #define X_BOOL(sec,key,member,def,cliLong,cliShort,cliValue) bool member;
    #define X_INT(sec,key,member,def,cliLong,cliShort)  int  member;
    #define X_STRING(sec,key,member,def,cliLong,cliShort) XString member;
        GAMECONFIG_FIELDS
    #undef X_BOOL
    #undef X_INT
    #undef X_STRING

    // Non-INI members (not persisted)
    int screenMode;

    CGameConfig();
    CGameConfig &operator=(const CGameConfig &config);

    bool HasPath(PathCategory category) const;
    const char *GetPath(PathCategory category) const;
    void SetPath(PathCategory category, const char *path);
    bool ResetPath(PathCategory category = ePathCategoryCount);
    bool EnsureConfigPath();
    void SetRuntimeBasePath(const char *path);
    const char *GetRuntimeBasePath() const;
    bool ResolvePath(PathCategory category, XString &outPath, bool trailing = false) const;

    void LoadFromIni(const char *filename = "");
    bool SaveToIni(const char *filename = "");

private:
    XString m_Paths[ePathCategoryCount];
    XString m_RuntimeBasePath;

    // Auto-generated enum indices for loaded value snapshots
    enum {
        #define X_BOOL(sec,key,member,def,cliLong,cliShort,cliValue) eLoadedBool_##member,
        #define X_INT(sec,key,member,def,cliLong,cliShort)  eLoadedInt_##member,
        #define X_STRING(sec,key,member,def,cliLong,cliShort) eLoadedString_##member,
            GAMECONFIG_FIELDS
        #undef X_BOOL
        #undef X_INT
        #undef X_STRING
        eLoadedSentinel
    };

    struct FieldSnapshot
    {
        bool hasLoadedValue;
        XString loadedValue;
    };

    FieldSnapshot m_FieldSnapshots[eLoadedSentinel];

    unsigned long m_ConfigTimestampLow;
    unsigned long m_ConfigTimestampHigh;
    bool m_ConfigTimestampValid;
    XString m_LastConfigAbsolutePath;

    void ResetFieldSnapshots();
    void StoreLoadedValue(int index, const XString &value);
    bool CanAcceptExternalChange(int index, const XString &currentValue) const;
    bool TryAcceptExternalValue(int index, const XString &currentValue, const XString &externalValue);
    void CaptureFieldValuesAsLoaded();
    template <typename TValue>
    void CaptureFieldValueAsLoaded(int index, const TValue &value);
    void MergeExternalFieldValue(const char *filename, const char *section, const char *key, bool &member, int index);
    void MergeExternalFieldValue(const char *filename, const char *section, const char *key, int &member, int index);
    void MergeExternalFieldValue(const char *filename, const char *section, const char *key, XString &member, int index);
    void MergeExternalChanges(const char *filename);
    void SetLastConfigAbsolutePath(const char *path);
    bool IsSameConfigPath(const char *path) const;
};

#endif // PLAYER_GAMECONFIG_H
