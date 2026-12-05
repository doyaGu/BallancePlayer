// Ballance Installer copies the original game's data to where Ballance reads
// it: next to the Bin folder of a Windows or Linux package, or into the user's
// Ballance folder for the macOS app.
//
//   BallanceInstaller             asks for the original game folder
//   BallanceInstaller <folder>    installs from <folder> without dialogs
//   BallanceInstaller --check     prints its name; release checks use it
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#endif

#include "GameData.h"

enum Choice
{
    eFirst,
    eSecond,
};

static const char *const kChoose = "Choose Folder…";
static const char *const kChooseAnother = "Choose Another";
static const char *const kQuit = "Quit";

static Choice Ask(SDL_MessageBoxFlags flags, const std::string &text, const char *first, const char *second)
{
    const SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, eFirst, first},
        {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, eSecond, second},
    };
    const SDL_MessageBoxData data = {flags, NULL, "Ballance Installer", text.c_str(), second ? 2 : 1, buttons, NULL};
    int button = eSecond;
    if (!SDL_ShowMessageBox(&data, &button))
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to show a message box: %s", SDL_GetError());
    return button == eFirst ? eFirst : eSecond;
}

struct FolderChoice
{
    bool done = false;
    bool failed = false;
    std::string path;
};

static void SDLCALL OnFolderChosen(void *userdata, const char *const *files, int)
{
    FolderChoice *choice = static_cast<FolderChoice *>(userdata);
    if (!files)
    {
        choice->failed = true;
        choice->path = SDL_GetError();
    }
    else if (files[0])
    {
        choice->path = files[0];
    }
    choice->done = true;
}

// The chosen folder; empty when the player cancels. failed reports that no
// dialog could be shown, with the reason in the returned text.
static std::string ChooseFolder(bool &failed)
{
    FolderChoice choice;
    SDL_ShowOpenFolderDialog(OnFolderChosen, &choice, NULL, NULL, false);
    while (!choice.done)
    {
        SDL_PumpEvents();
        SDL_Delay(10);
    }
    failed = choice.failed;
    return choice.path;
}

static std::string MissingItemsText(const std::vector<std::string> &missing)
{
    std::string text = "This folder does not contain:\n\n";
    for (const std::string &item : missing)
        text += "    " + item + "\n";
    return text + "\nThe game may not work without them.";
}

// Installs into gameDir. playerPath, if not empty, is the player that the
// finished dialog offers to start.
static bool Install(const std::string &gameDir, const std::string &playerPath)
{
    const std::string request =
        "choose the folder of your original Ballance installation, the one that contains base.cmo. "
        "Its game data is copied; the original stays untouched.";
    const std::string intro = gamedata::HasGameData(gameDir)
        ? "The game data is already installed. To replace it, " + request
        : "Ballance needs the data of the original game. To install it, " + request;
    if (Ask(SDL_MESSAGEBOX_INFORMATION, intro, kChoose, kQuit) != eFirst)
        return false;

    for (;;)
    {
        bool failed = false;
        const std::string source = ChooseFolder(failed);
        if (failed)
        {
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to show the folder dialog: %s", source.c_str());
            Ask(SDL_MESSAGEBOX_ERROR,
                "No folder dialog could be opened: " + source +
                    "\n\nRun BallanceInstaller from a terminal with the folder of your original Ballance "
                    "installation as its argument instead.",
                "OK", NULL);
            return false;
        }
        if (source.empty())
            return false;

        const std::vector<std::string> missing = gamedata::FindMissingItems(source);
        if (!missing.empty() &&
            Ask(SDL_MESSAGEBOX_WARNING, MissingItemsText(missing), "Install Anyway", kChooseAnother) != eFirst)
            continue;

        std::string error;
        SDL_Log("Installing game data from %s into %s", source.c_str(), gameDir.c_str());
        if (gamedata::ImportGameData(source, gameDir, error) && gamedata::HasGameData(gameDir))
        {
            if (playerPath.empty())
            {
                Ask(SDL_MESSAGEBOX_INFORMATION, "The game data is installed. Open Ballance to play.", "OK", NULL);
            }
            else if (Ask(SDL_MESSAGEBOX_INFORMATION, "The game data is installed.", "Start Ballance", "Close") ==
                         eFirst &&
                     !gamedata::StartProgram(playerPath))
            {
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to start %s: %s", playerPath.c_str(),
                             SDL_GetError());
                Ask(SDL_MESSAGEBOX_ERROR, "Ballance could not be started.", "OK", NULL);
            }
            return true;
        }
        if (error.empty())
            error = "base.cmo is missing.";
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to install game data: %s", error.c_str());
        if (Ask(SDL_MESSAGEBOX_ERROR, "The game data could not be installed:\n\n" + error,
                kChooseAnother, kQuit) != eFirst)
            return false;
    }
}

static int InstallFromCommandLine(const std::string &source, const std::string &gameDir)
{
    const std::vector<std::string> missing = gamedata::FindMissingItems(source);
    if (!missing.empty())
        std::fprintf(stderr, "%s\n", MissingItemsText(missing).c_str());
    std::string error;
    if (!gamedata::ImportGameData(source, gameDir, error) || !gamedata::HasGameData(gameDir))
    {
        std::fprintf(stderr, "The game data could not be installed: %s\n",
                     error.empty() ? "base.cmo is missing." : error.c_str());
        return 1;
    }
    std::printf("Installed the game data into %s\n", gameDir.c_str());
    return 0;
}

#if defined(_WIN32)
// The installer is a GUI program: give its messages the console it was started
// from, unless they already go somewhere else.
static void AttachParentConsole()
{
    if (GetStdHandle(STD_OUTPUT_HANDLE) || !AttachConsole(ATTACH_PARENT_PROCESS))
        return;
    std::FILE *stream = NULL;
    freopen_s(&stream, "CONOUT$", "w", stdout);
    freopen_s(&stream, "CONOUT$", "w", stderr);
}

// argv holds the ANSI code page; the folder may need any character.
static std::string Utf8Argument(int index, char **)
{
    int count = 0;
    LPWSTR *arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    std::string result;
    if (arguments && index < count)
    {
        const int size = WideCharToMultiByte(CP_UTF8, 0, arguments[index], -1, NULL, 0, NULL, NULL);
        if (size > 1)
        {
            result.resize(size - 1);
            WideCharToMultiByte(CP_UTF8, 0, arguments[index], -1, &result[0], size, NULL, NULL);
        }
    }
    LocalFree(arguments);
    return result;
}
#else
static std::string Utf8Argument(int index, char **argv)
{
    return argv[index];
}
#endif

int main(int argc, char **argv)
{
    SDL_SetMainReady();
#if defined(_WIN32)
    AttachParentConsole();
#endif

    if (argc > 1 && std::strcmp(argv[1], "--check") == 0)
    {
        std::printf("Ballance Installer\n");
        return 0;
    }

    const char *base = SDL_GetBasePath();
    const std::string executableDir = base ? base : "";
    const bool bundle = gamedata::IsInAppBundle(executableDir);
    const std::string userDir = bundle ? gamedata::GetUserDirectory() : std::string();
    const std::string gameDir = executableDir.empty() ? std::string()
                                                      : gamedata::GetInstallDirectory(executableDir, userDir);
    const char *const failure = bundle ? "Failed to create the Ballance folder in Application Support."
                                       : "Failed to find the folder of BallanceInstaller.";

    if (argc > 1)
    {
        if (gameDir.empty())
        {
            std::fprintf(stderr, "%s\n", failure);
            return 1;
        }
        return InstallFromCommandLine(Utf8Argument(1, argv), gameDir);
    }

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to initialize video: %s", SDL_GetError());
        return 1;
    }
    bool installed = false;
    if (gameDir.empty())
        Ask(SDL_MESSAGEBOX_ERROR, failure, "OK", NULL);
    else
        installed = Install(gameDir, bundle ? std::string() : gamedata::ProgramPath(executableDir, "Player"));
    SDL_Quit();
    return installed ? 0 : 1;
}
