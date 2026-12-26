#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "CmdlineParser.h"
#include "GameConfig.h"
#include "GameData.h"
#include "UserLayout.h"
#include "GamePlayer.h"
#include "PlayerOptions.h"
#include "Logger.h"
#include "Utils.h"
#include "VxMath.h"

static bool EnsurePersistentConfigReady(CGameConfig &config);
static void ShowErrorMessage(const char *text);

int main(int argc, char **argv)
{
#ifndef _WIN32
    SDL_SetMainReady();
#endif
#ifdef __EMSCRIPTEN__
    setenv("BALLANCE_USER_CONFIG_HOME", "/user/settings", 1);
#endif
    XString runtimeBase = utils::GetExecutableDirectory();

    CmdlineParser parser(argc, argv);

    CGameConfig persistentConfig;
    persistentConfig.SetRuntimeBasePath(runtimeBase.CStr());

    // An app bundle keeps the game data, settings and log in the user's Ballance folder.
    const bool appImage = gamedata::IsInAppImage(runtimeBase.CStr());
    const bool userLayout = userlayout::UsesUserData(runtimeBase.CStr());
    if (userLayout)
    {
        const XText userDir = gamedata::GetUserDirectory();
        if (userDir.IsEmpty())
        {
            ShowErrorMessage("Failed to create the per-user Ballance folder.");
            return -1;
        }
        userlayout::Apply(persistentConfig, runtimeBase.CStr(), userDir.CStr());
    }
    playeroptions::ApplyPathOptions(persistentConfig, parser);
    if (userLayout)
        userlayout::SeedConfig(runtimeBase.CStr(), persistentConfig.GetPath(eConfigPath));

    if (!EnsurePersistentConfigReady(persistentConfig))
        return -1;

    persistentConfig.LoadFromIni();
    CGameConfig runtimeConfig = persistentConfig;
    bool cli[CGameConfig::eFieldCount] = {};
    if (!playeroptions::ApplyRuntimeOptions(runtimeConfig, parser, cli))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "Invalid rasterizer selection: use --rasterizer auto|sdlgpu|opengl|webgpu|null or --video-driver N; "
                     "the two selectors are mutually exclusive.");
        return 2;
    }

    bool overwrite = runtimeConfig.logMode != eLogAppend;
    XString logPath;
    CLogger::Get().Open(runtimeConfig.ResolvePath(eLogPath, logPath) ? logPath.CStr() : runtimeConfig.GetPath(eLogPath), overwrite);
    if (runtimeConfig.verbose)
        CLogger::Get().SetLevel(CLogger::LEVEL_DEBUG);

    // Point a player without the original game's data at Ballance Installer.
    XString gameDir;
    runtimeConfig.ResolvePath(eRootPath, gameDir, true);
    XString cmoPath = utils::ResolvePathAgainstBase(gameDir.CStr(), runtimeConfig.GetPath(eCmoPath), false);
    if (!utils::FileOrDirectoryExists(cmoPath.CStr()))
    {
        CLogger::Get().Error("No game data: %s is missing", cmoPath.CStr());
        const XText installer = gamedata::ProgramPath(runtimeBase.CStr(), "Installer");
        if ((userLayout && !appImage) || !utils::FileOrDirectoryExists(installer.CStr()))
        {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "Ballance",
                                     userLayout ? "The game data is not installed yet. Open Ballance Installer, in "
                                                  "Applications or on the Ballance disk image, and choose your "
                                                  "original Ballance folder."
                                                : "The game data is not installed yet. Copy it from your original "
                                                  "Ballance folder, as README.txt explains.",
                                     NULL);
            return 1;
        }
        const SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 1, "Install Game Data…"},
            {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"},
        };
        const SDL_MessageBoxData box = {
            SDL_MESSAGEBOX_INFORMATION, NULL, "Ballance",
            "The game data is not installed yet. Ballance Installer copies it from your original Ballance folder.",
            2, buttons, NULL};
        int button = 0;
        SDL_ShowMessageBox(&box, &button);
        if (button == 1 && !gamedata::StartProgram(installer, appImage))
        {
            CLogger::Get().Error("Failed to start %s: %s", installer.CStr(), SDL_GetError());
            ShowErrorMessage("Failed to start Ballance Installer.");
            return 1;
        }
        return 0;
    }

    VxInitializeMathEnvironment();
    CGamePlayer player;
    if (!player.Init(runtimeConfig, persistentConfig, cli))
    {
        CLogger::Get().Error("Failed to initialize player!");
        ShowErrorMessage(player.GetStartupError());
        return -1;
    }

    VxInitializeMathEnvironment();
    CLogger::Get().Debug("Loading game composition: %s", runtimeConfig.GetPath(eCmoPath));
    if (!player.Load(runtimeConfig.GetPath(eCmoPath)))
    {
        CLogger::Get().Error("Failed to load game composition!");
        ShowErrorMessage("Failed to load game composition!");
        player.Shutdown();
        return -1;
    }

    player.Play();
    player.Run();
    player.Shutdown();

    return 0;
}

static bool EnsurePersistentConfigReady(CGameConfig &config)
{
    if (!config.EnsureConfigPath())
    {
        ShowErrorMessage("Failed to determine configuration file path.");
        return false;
    }

    if (utils::FileOrDirectoryExists(config.GetPath(eConfigPath)))
        return true;

    return config.SaveToIni();
}

static void ShowErrorMessage(const char *text)
{
#ifdef __EMSCRIPTEN__
    EM_ASM({ Module.reportError(UTF8ToString($0)); }, text ? text : "Player initialization failed");
#else
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Error", text ? text : "Error", NULL);
#endif
}
