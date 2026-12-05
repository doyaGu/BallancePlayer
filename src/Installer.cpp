// Ballance Installer: imports the original game's data into the user's
// Ballance folder, where the Ballance app looks for it.
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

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
    std::string path;
};

static void SDLCALL OnFolderChosen(void *userdata, const char *const *files, int)
{
    FolderChoice *choice = static_cast<FolderChoice *>(userdata);
    if (!files)
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to show the folder dialog: %s", SDL_GetError());
    else if (files[0])
        choice->path = files[0];
    choice->done = true;
}

static std::string ChooseFolder()
{
    FolderChoice choice;
    SDL_ShowOpenFolderDialog(OnFolderChosen, &choice, NULL, NULL, false);
    while (!choice.done)
    {
        SDL_PumpEvents();
        SDL_Delay(10);
    }
    return choice.path;
}

static bool Install(const std::string &gameDir)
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
        const std::string source = ChooseFolder();
        if (source.empty())
            return false;

        const std::vector<std::string> missing = gamedata::FindMissingItems(source);
        if (!missing.empty())
        {
            std::string text = "This folder does not contain:\n\n";
            for (const std::string &item : missing)
                text += "    " + item + "\n";
            text += "\nThe game may not work without them.";
            if (Ask(SDL_MESSAGEBOX_WARNING, text, "Install Anyway", kChooseAnother) != eFirst)
                continue;
        }

        std::string error;
        SDL_Log("Installing game data from %s into %s", source.c_str(), gameDir.c_str());
        if (gamedata::ImportGameData(source, gameDir, error) && gamedata::HasGameData(gameDir))
        {
            Ask(SDL_MESSAGEBOX_INFORMATION,
                "The game data is installed. Open Ballance to play.", "OK", NULL);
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

int main(int argc, char **argv)
{
    SDL_SetMainReady();

    // Release verification starts the installer this way to check that it loads.
    if (argc > 1 && std::strcmp(argv[1], "--check") == 0)
    {
        std::printf("Ballance Installer\n");
        return 0;
    }

    if (!SDL_Init(SDL_INIT_VIDEO))
    {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Failed to initialize video: %s", SDL_GetError());
        return 1;
    }
    const std::string userDir = gamedata::GetUserDirectory();
    bool installed = false;
    if (userDir.empty())
        Ask(SDL_MESSAGEBOX_ERROR, "Failed to create the Ballance folder in Application Support.", "OK", NULL);
    else
        installed = Install(gamedata::GetGameDirectory(userDir));
    SDL_Quit();
    return installed ? 0 : 1;
}
