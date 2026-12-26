#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <tchar.h>
#include <TlHelp32.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

#include "CmdlineParser.h"
#include "GameConfig.h"
#include "GamePlayer.h"
#include "PlayerOptions.h"
#include "Splash.h"
#include "LockGuard.h"
#include "Logger.h"
#include "Utils.h"

#define ARRAY_NUM(Array) \
    (sizeof(Array) / sizeof(Array[0]))

#define PROCESS_EXIT_TIMEOUT_MS 2000

static HANDLE CreateNamedMutex();
static void EnableDpiAwareness();
static void UseExecutableDirectoryAsWorkingDirectory();
static bool EnsurePersistentConfigReady(HINSTANCE hInstance, CGameConfig &config);
static bool GetProcessExecutablePath(DWORD processId, TCHAR *exePath, size_t exePathSize);
static bool ForceExitOtherInstances(const TCHAR *exePath, const TCHAR *exeName);
static bool LaunchRestartProcess(const std::string &cmdArgs);

int APIENTRY _tWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPTSTR lpCmdLine, int nCmdShow)
{
    UseExecutableDirectoryAsWorkingDirectory();

#ifdef UNICODE
    int size = utils::WcharToChar(lpCmdLine, NULL, 0);
    std::vector<char> args(size > 0 ? size : 1, 0);
    if (size > 0)
        utils::WcharToChar(lpCmdLine, &args[0], size);
    const char *commandLine = &args[0];
#else
    const char *commandLine = lpCmdLine;
#endif
    CmdlineParser parser(commandLine);

    HANDLE hMutex = CreateNamedMutex();
    if (!hMutex)
    {
        TCHAR exePath[MAX_PATH];
        DWORD length = ::GetModuleFileName(NULL, exePath, ARRAY_NUM(exePath));
        if (length > 0 && length < ARRAY_NUM(exePath))
        {
            const TCHAR *exeName = _tcsrchr(exePath, TEXT('\\'));
            exeName = exeName ? exeName + 1 : exePath;

            TCHAR msg[512];
            _sntprintf(msg, ARRAY_NUM(msg),
                       TEXT("Another game instance (%s) is running. Do you want to force exit it?"), exeName);
            msg[ARRAY_NUM(msg) - 1] = TEXT('\0');

            int result = ::MessageBox(NULL, msg, TEXT("Warning"), MB_YESNO | MB_ICONQUESTION);
            if (result == IDYES)
            {
                ForceExitOtherInstances(exePath, exeName);
                ::Sleep(100);
                hMutex = CreateNamedMutex();
            }
        }

        if (!hMutex)
        {
            return -1;
        }
    }

    bool restartRequested = false;
    std::string restartArgs;

    {
        LockGuard guard(hMutex);

        CGameConfig persistentConfig;

        playeroptions::ApplyPathOptions(persistentConfig, parser);

        if (!EnsurePersistentConfigReady(hInstance, persistentConfig))
            return -1;

        persistentConfig.LoadFromIni();
        CGameConfig runtimeConfig = persistentConfig;
        bool cliOverridden[CGameConfig::eFieldCount];
        playeroptions::ApplyRuntimeOptions(runtimeConfig, parser, cliOverridden, CGameConfig::eFieldCount);

        bool overwrite = true;
        if (runtimeConfig.logMode == eLogAppend)
            overwrite = false;

        CLogger::Get().Open(runtimeConfig.GetPath(eLogPath), overwrite);
        if (runtimeConfig.verbose)
            CLogger::Get().SetLevel(CLogger::LEVEL_DEBUG);

        EnableDpiAwareness();

        CSplash splash(hInstance);
        splash.Show();

        CGamePlayer player;
        player.SetLaunchMetadata(commandLine, cliOverridden, CGameConfig::eFieldCount);
        if (!player.Init(runtimeConfig, persistentConfig, hInstance))
        {
            CLogger::Get().Error("Failed to initialize player!");
            ::MessageBox(NULL, TEXT("Failed to initialize player!"), TEXT("Error"), MB_OK);
            return -1;
        }

        CLogger::Get().Debug("Loading game composition: %s", runtimeConfig.GetPath(eCmoPath));
        if (!player.Load(runtimeConfig.GetPath(eCmoPath)))
        {
            CLogger::Get().Error("Failed to load game composition!");
            ::MessageBox(NULL, TEXT("Failed to load game composition!"), TEXT("Error"), MB_OK);
            player.Shutdown();
            return -1;
        }

        player.Play();
        player.Run();
        restartRequested = player.IsRestartRequested();
        restartArgs = player.GetRestartCommandLine();
        player.Shutdown();
    }

    if (restartRequested)
        LaunchRestartProcess(restartArgs);

    return 0;
}

static bool LaunchRestartProcess(const std::string &cmdArgs)
{
    char exePath[MAX_PATH];
    DWORD len = ::GetModuleFileNameA(NULL, exePath, MAX_PATH);
    if (len == 0 || len >= MAX_PATH)
        return false;

    std::string fullCmdLine = std::string("\"") + exePath + "\"";
    if (!cmdArgs.empty())
        fullCmdLine += " " + cmdArgs;

    fullCmdLine += '\0'; // CreateProcessA needs a writable, terminated buffer.
    STARTUPINFOA si = {0};
    PROCESS_INFORMATION pi = {0};
    si.cb = sizeof(si);

    if (!::CreateProcessA(exePath, &fullCmdLine[0], NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
        return false;

    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    return true;
}

static HANDLE CreateNamedMutex()
{
    char buf[MAX_PATH];
    char drive[4];
    char dir[MAX_PATH];
    char filename[MAX_PATH];

    if (!::GetModuleFileNameA(NULL, buf, MAX_PATH))
    {
        CLogger::Get().Error("Failed to get module filename, error code: %d", GetLastError());
        return NULL;
    }

    _splitpath(buf, drive, dir, filename, NULL);
    _snprintf(buf, MAX_PATH, "%s%s", drive, dir);

    unsigned int crc32 = 0;
    utils::CRC32(buf, strlen(buf), 0, &crc32);
    _snprintf(buf, MAX_PATH, "Ballance-%X", crc32);

    HANDLE hMutex = ::CreateMutexA(NULL, FALSE, buf);
    DWORD error = ::GetLastError();

    if (!hMutex)
    {
        CLogger::Get().Error("Failed to create mutex, error code: %d", error);
        return NULL;
    }

    if (error == ERROR_ALREADY_EXISTS)
    {
        ::CloseHandle(hMutex);
        return NULL;
    }

    return hMutex;
}

static bool GetProcessExecutablePath(DWORD processId, TCHAR *exePath, size_t exePathSize)
{
    if (!exePath || exePathSize == 0)
        return false;

    exePath[0] = TEXT('\0');

    HANDLE hSnapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, processId);
    if (hSnapshot == INVALID_HANDLE_VALUE)
        return false;

    MODULEENTRY32 me32;
    me32.dwSize = sizeof(MODULEENTRY32);

    bool found = false;
    if (::Module32First(hSnapshot, &me32))
    {
        _tcsncpy(exePath, me32.szExePath, exePathSize - 1);
        exePath[exePathSize - 1] = TEXT('\0');
        found = exePath[0] != TEXT('\0');
    }

    ::CloseHandle(hSnapshot);
    return found;
}

static bool ForceExitOtherInstances(const TCHAR *exePath, const TCHAR *exeName)
{
    DWORD currentPid = ::GetCurrentProcessId();
    HANDLE hSnapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnapshot == INVALID_HANDLE_VALUE)
        return false;

    PROCESSENTRY32 pe32;
    pe32.dwSize = sizeof(PROCESSENTRY32);

    if (!::Process32First(hSnapshot, &pe32))
    {
        ::CloseHandle(hSnapshot);
        return false;
    }

    bool terminatedAny = false;
    do
    {
        if (pe32.th32ProcessID == currentPid)
            continue;

        if (_tcsicmp(pe32.szExeFile, exeName) != 0)
            continue;

        TCHAR processExePath[MAX_PATH];
        if (!GetProcessExecutablePath(pe32.th32ProcessID, processExePath, ARRAY_NUM(processExePath)) ||
            _tcsicmp(processExePath, exePath) != 0)
            continue;

        HANDLE hProcess = ::OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe32.th32ProcessID);
        if (hProcess)
        {
            if (::TerminateProcess(hProcess, 0) &&
                ::WaitForSingleObject(hProcess, PROCESS_EXIT_TIMEOUT_MS) == WAIT_OBJECT_0)
            {
                terminatedAny = true;
            }
            ::CloseHandle(hProcess);
        }
    } while (::Process32Next(hSnapshot, &pe32));

    ::CloseHandle(hSnapshot);
    return terminatedAny;
}

static void UseExecutableDirectoryAsWorkingDirectory()
{
    char modulePath[MAX_PATH];
    DWORD len = ::GetModuleFileNameA(NULL, modulePath, MAX_PATH);
    if (len > 0 && len < MAX_PATH)
        utils::SetCurrentDirectoryToFileDirectory(modulePath);
}

static bool EnsurePersistentConfigReady(HINSTANCE hInstance, CGameConfig &config)
{
    if (!config.EnsureConfigPath())
    {
        ::MessageBox(NULL, TEXT("Failed to determine configuration file path."), TEXT("Error"), MB_OK | MB_ICONERROR);
        return false;
    }

    if (utils::FileOrDirectoryExists(config.GetPath(eConfigPath)))
        return true;

    if (config.SaveToIni())
        return true;

    ::MessageBox(NULL, TEXT("Failed to create default configuration file."), TEXT("Error"), MB_OK | MB_ICONERROR);
    return false;
}

static void EnableDpiAwareness()
{
    // DPI awareness enums and types for VC6.0 compatibility
#ifndef PROCESS_DPI_UNAWARE
#define PROCESS_DPI_UNAWARE 0
#define PROCESS_SYSTEM_DPI_AWARE 1
#define PROCESS_PER_MONITOR_DPI_AWARE 2
#endif

#ifndef DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE
    typedef HANDLE DPI_AWARENESS_CONTEXT;
#define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE ((DPI_AWARENESS_CONTEXT) - 3)
#define DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 ((DPI_AWARENESS_CONTEXT) - 4)
#endif

    // Function pointer types
    typedef HRESULT(WINAPI *PFN_SetProcessDpiAwareness)(int);
    typedef DPI_AWARENESS_CONTEXT(WINAPI *PFN_SetThreadDpiAwarenessContext)(DPI_AWARENESS_CONTEXT);
    typedef BOOL(WINAPI *PFN_SetProcessDPIAware)();

    // Since VC6.0 lacks many modern Windows types, we'll use a simpler approach
    // to check the Windows version using GetVersionEx()
    BOOL isWin10OrGreater = FALSE;
    BOOL isWin81OrGreater = FALSE;

    OSVERSIONINFO osvi;
    ::ZeroMemory(&osvi, sizeof(OSVERSIONINFO));
    osvi.dwOSVersionInfoSize = sizeof(OSVERSIONINFO);

    if (::GetVersionEx(&osvi))
    {
        // Windows 10 is 6.2+ (reported as 6.2 due to compatibility)
        // Windows 8.1 is 6.3
        if (osvi.dwMajorVersion > 6 ||
            (osvi.dwMajorVersion == 6 && osvi.dwMinorVersion >= 3))
        {
            isWin81OrGreater = TRUE;
        }

        // For Windows 10, we can't reliably detect it this way,
        // but we'll try loading the Windows 10 specific API
        isWin10OrGreater = (osvi.dwMajorVersion > 6);
    }

    // Try Windows 10+ API first
    if (isWin10OrGreater)
    {
        HINSTANCE user32_dll = ::LoadLibraryA("user32.dll");
        if (user32_dll)
        {
            PFN_SetThreadDpiAwarenessContext SetThreadDpiAwarenessContextFn =
                (PFN_SetThreadDpiAwarenessContext)::GetProcAddress(user32_dll, "SetThreadDpiAwarenessContext");
            if (SetThreadDpiAwarenessContextFn)
            {
                SetThreadDpiAwarenessContextFn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
                ::FreeLibrary(user32_dll);
                return;
            }
            ::FreeLibrary(user32_dll);
        }
    }

    // Try Windows 8.1+ API
    if (isWin81OrGreater)
    {
        HINSTANCE shcore_dll = ::LoadLibraryA("shcore.dll");
        if (shcore_dll)
        {
            PFN_SetProcessDpiAwareness SetProcessDpiAwarenessFn =
                (PFN_SetProcessDpiAwareness)::GetProcAddress(shcore_dll, "SetProcessDpiAwareness");
            if (SetProcessDpiAwarenessFn)
            {
                SetProcessDpiAwarenessFn(PROCESS_PER_MONITOR_DPI_AWARE);
                ::FreeLibrary(shcore_dll);
                return;
            }
            ::FreeLibrary(shcore_dll);
        }
    }

    // Fall back to Windows Vista+ API
    HINSTANCE user32_dll = ::LoadLibraryA("user32.dll");
    if (user32_dll)
    {
        PFN_SetProcessDPIAware SetProcessDPIAwareFn =
            (PFN_SetProcessDPIAware)::GetProcAddress(user32_dll, "SetProcessDPIAware");
        if (SetProcessDPIAwareFn)
        {
            SetProcessDPIAwareFn();
        }
        ::FreeLibrary(user32_dll);
    }
}
