// Link the production VC6 objects into a console probe for host_process.py.
#include "HostApi.h"
#include <stdio.h>
#include <stdlib.h>

#if _MSC_VER != 1200
#error Use the Visual C++ 6 compiler for this probe
#endif

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; } } while (0)

class Runtime : public IPlayerHostRuntime
{
public:
    CGameConfig config;
    CGameConfig &GetRuntimeConfig() { return config; }
    const CGameConfig &GetRuntimeConfig() const { return config; }
    CGameConfig &GetPersistentConfig() { return config; }
    const CGameConfig &GetPersistentConfig() const { return config; }
    void *GetMainWindowHandle() const { return NULL; }
    void *GetRenderWindowHandle() const { return NULL; }
    bool IsRenderFullscreen() const { return false; }
    bool IsWindowFocused() const { return true; }
    bool IsModalDialogOpen() const { return false; }
    bool IsRestartSupported() const { return false; }
    bool IsRestartScheduled() const { return false; }
    std::string GetExecutablePath() const { return "Player.exe"; }
    int GetDriverCount() const { return 2; }
    bool GetDriverInfo(int, std::string &, std::string &, int &, unsigned int &) const { return false; }
    bool GetRawDisplayModes(int, std::vector<PlayerDisplayModeEntry> &) const { return false; }
    int FindScreenMode(int, int, int, int) const { return -1; }
    void ApplyVerbose(bool) {}
    void PauseInput(bool) {}
    void ApplyClipCursor(bool) {}
    void ApplyWindowedStyle() {}
    bool ApplyWindowPosition(int, int, bool, int &, int &) { return false; }
    bool ApplyDisplayTransition(bool, int, int, bool, bool, bool &modeApplied, std::string &) { modeApplied = false; return false; }
    bool ScheduleRestart(bp_uint32_t) { return false; }
};

static bp_int32_t BP_CDECL Step(void *p)
{
    return ++*static_cast<int *>(p) % 2 ? BP_ERROR_BUSY : BP_OK;
}

static void BP_CDECL Notify(void *p) { ++*static_cast<int *>(p); }

static int Probe(const std::string &mode, const std::string &dir)
{
    Runtime runtime;
    PlayerHostService service;
    service.Attach(&runtime, NULL, 0);
    service.RegisterActive();
    const void *api = NULL;
    CHECK(BP_GetHostInterface("player.host", 1, &api) == BP_OK);
    const BP_HostInterface *host = static_cast<const BP_HostInterface *>(api);
    CHECK(host->Header.MinorVersion == 0 && host->Header.StructSize == 44);
    CHECK(host->HasInstallationLock() == 0);
    PlayerInstall::Use &use = PlayerInstall::ActiveUse();
    std::string root = dir + "\\A";
    std::vector<std::string> paths;
    paths.push_back(mode == "parent" ? root + "\\ModLoader\\Plugins" : dir + "\\shared\\Plugins");
    try {
        use.Acquire((root + "\\.").c_str(), paths);
    } catch (const std::runtime_error &err) {
        if (mode == "absent") return 0;
        CHECK(mode == "pending" && !strcmp(err.what(), "unfinished installation transaction"));
        CHECK(!use);
        return 0;
    }
    if (mode == "busy") { CHECK(!use); return 0; }
    CHECK(use && host->HasInstallationLock() == 1);
    char path[MAX_PATH * 3];
    size_t n = 0;
    CHECK(host->GetPath(BP_PATH_ROOT, path, sizeof(path), &n) == BP_OK && use.gameRoot == path);

    if (mode == "metadata") {
        BP_HostInfo info = {0};
        info.StructSize = sizeof(info);
        CHECK(host->GetHostInfo(&info) == BP_OK);
        bp_uint32_t count = 0;
        CHECK(BP_GetHostInterface("player.config", 1, &api) == BP_OK);
        const BP_ConfigInterface *config = static_cast<const BP_ConfigInterface *>(api);
        CHECK(config->Header.MinorVersion == 0 && config->GetSettingCount(&count) == BP_OK && count);
        CHECK(BP_GetHostInterface("player.display", 1, &api) == BP_OK);
        const BP_DisplayInterface *display = static_cast<const BP_DisplayInterface *>(api);
        CHECK(display->Header.MinorVersion == 0 && display->GetDriverCount(&count) == BP_OK && count == 2);
        FILE *f = fopen((dir + "\\host.json").c_str(), "w");
        CHECK(f);
        fputs(host->GetCapabilities(), f);
        fclose(f);
        f = fopen((dir + "\\version").c_str(), "w");
        CHECK(f);
        fprintf(f, "%s\n%u.%u.%u.%u", info.VersionString, info.VersionMajor, info.VersionMinor,
                info.VersionPatch, info.VersionTweak);
        fclose(f);
        PlayerLifecycle::ReleaseInstallation(use);
        return 0;
    }
    if (mode == "normal" || mode == "quarantine") {
        int step = 0;
        CHECK(host->RegisterCleanup(&step, Step, Notify) == BP_OK);
        CHECK(!PlayerLifecycle::Ready() && PlayerLifecycle::Ready());
        PlayerLifecycle::Exit();
        PlayerLifecycle::Exit();
        CHECK(step == 3 && !PlayerLifecycle::Ready());
        if (mode == "normal") CHECK(host->CompleteCleanup(&step) == BP_OK);
        PlayerLifecycle::ReleaseInstallation(use);
        CHECK(PlayerLifecycle::CanStart() == (mode == "normal"));
    } else {
        CHECK(mode == "reader" || mode == "parent");
    }
    FILE *ready = fopen((dir + "\\ready").c_str(), "w");
    CHECK(ready);
    fclose(ready);
    CHECK(getchar() == 'x');
    return 0;
}

int main()
{
    CHECK(getenv("BP_CASE") && getenv("BP_SANDBOX"));
    try {
        return Probe(getenv("BP_CASE"), getenv("BP_SANDBOX"));
    } catch (const std::exception &e) {
        fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
