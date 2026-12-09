#include <windows.h>
#include <wchar.h>
#include <wctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <array>
#include <string>

#if !defined(DEDICATED)

#define DLL_EXPORT extern "C" __declspec(dllexport)

DLL_EXPORT DWORD NvOptimusEnablement = 1;
DLL_EXPORT int AmdPowerXpressRequestHighPerformance = 1;

DLL_EXPORT bool BSecureAllowed(unsigned char *, int, int)
{
    return true;
}

DLL_EXPORT int CountFilesCompletedTrustCheck()
{
    return 0;
}

DLL_EXPORT int CountFilesNeedTrustCheck()
{
    return 0;
}

DLL_EXPORT int GetTotalFilesLoaded()
{
    return 0;
}

DLL_EXPORT int RuntimeCheck(int, int)
{
    return 0;
}

#endif

#if defined(DEDICATED)
#define LAUNCHER_LIB "dedicated"
#define SYMBOL_NAME "DedicatedMain"
#else
#define LAUNCHER_LIB "launcher"
#define SYMBOL_NAME "LauncherMain"
#endif

typedef int (*OldLauncherMain_t)(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nShowCmd);
typedef int (*NewLauncherMain_t)(bool bSecure, HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nShowCmd);

// FIXME: is this reliable enough? necroed code from ages ago, not sure how well it was tested
static bool UseNewLauncherMain(const void *prologue)
{
#if defined(DEDICATED) || !defined(_M_IX86)
    return false;
#else
    const uint8_t *p = static_cast<const uint8_t *>(prologue);

    return (p[0] == 0x55 // push ebp
        && p[1] == 0x8B && p[2] == 0xEC // mov ebp, esp
        && p[6] == 0x8B && p[7] == 0x45 && p[8] == 0x0C); // mov eax, [ebp+0x0C]
#endif
}

// csgo_gc/main.cpp
void InstallGC(bool dedicated);

static void ErrorMessageBox(const wchar_t *format, ...)
{
    va_list ap;
    wchar_t buffer[4096];

    va_start(ap, format);
    _vsnwprintf_s(buffer, std::size(buffer), format, ap);
    va_end(ap);

    MessageBoxW(nullptr, buffer, L"csgo_gc", MB_OK | MB_ICONERROR);
}

static const wchar_t *LastErrorString()
{
    static wchar_t buffer[4096];

    buffer[0] = '\0';

    int error = GetLastError();

    int result = FormatMessageW(
        FORMAT_MESSAGE_FROM_SYSTEM
            | FORMAT_MESSAGE_IGNORE_INSERTS
            | FORMAT_MESSAGE_MAX_WIDTH_MASK,
        nullptr,
        error,
        0,
        buffer,
        std::size(buffer),
        nullptr);

    if (!result)
    {
        _snwprintf_s(buffer, std::size(buffer), L"Unknown error (%d)", error);
    }

    return buffer;
}

static void *LoadModuleAndFindSymbol(const wchar_t *abosoluteModulePath, const char *symbol)
{
    HMODULE module = LoadLibraryExW(abosoluteModulePath, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module)
    {
        ErrorMessageBox(L"Could not load '%s':\n%s", abosoluteModulePath, LastErrorString());
        return nullptr;
    }

    void *function = GetProcAddress(module, symbol);
    if (!function)
    {
        ErrorMessageBox(L"Could not find '%S' from '%s':\n%s", symbol, abosoluteModulePath, LastErrorString());
        return nullptr;
    }

    return function;
}

// this build: the game ALWAYS runs with -insecure (VAC module is not loaded, VAC-secured servers refuse the
// client). The engine reads the command line with GetCommandLine(), so if -insecure is missing the exe restarts
// itself once with it added.
static bool HasParam(const wchar_t *cmd, const wchar_t *param)
{
    size_t paramLen = wcslen(param);
    const wchar_t *p = cmd;
    while ((p = wcsstr(p, param)) != nullptr)
    {
        bool startOk = (p == cmd) || iswspace(p[-1]) || p[-1] == L'"';
        wchar_t after = p[paramLen];
        bool endOk = (after == L'\0') || iswspace(after) || after == L'"';
        if (startOk && endOk)
        {
            return true;
        }
        p += paramLen;
    }
    return false;
}

// the parameters the game always gets when they are missing from the command line
static std::wstring MissingParams(const wchar_t *cmd)
{
    std::wstring add;
    if (!HasParam(cmd, L"-insecure"))
    {
        add += L" -insecure";
    }
    return add;
}

#if !defined(DEDICATED)
// 2015 build: sound crackle fix. CS:GO 2015 mixes sound on the main thread (no snd_mix_async like 2023),
// but Steam\userdata\<user>\730\local\cfg\config.cfg still holds the 2023 game's snd_mixahead "0.025" -> every
// frame hitch > 25 ms crackles. That file is executed AFTER autoexec.cfg and the launch options (tested), so the
// value is fixed in the file itself before the game starts: below 0.05 -> "0.1" (= the 2015 engine's own default).
// The game writes the file back with the value it runs with, so a player's own choice of 0.05 or more stays.
static void FixSoundMixAhead()
{
    wchar_t steamPath[MAX_PATH];
    DWORD size = sizeof(steamPath);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, steamPath, &size) != ERROR_SUCCESS)
    {
        return;
    }

    DWORD user = 0;
    size = sizeof(user);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam\\ActiveProcess", L"ActiveUser", RRF_RT_REG_DWORD, nullptr, &user, &size) != ERROR_SUCCESS || !user)
    {
        return;
    }

    std::wstring path = std::wstring(steamPath) + L"\\userdata\\" + std::to_wstring(user) + L"\\730\\local\\cfg\\config.cfg";

    FILE *f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f)
    {
        return;
    }

    std::string text;
    char chunk[4096];
    size_t n;
    while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0)
    {
        text.append(chunk, n);
    }
    fclose(f);

    const std::string key = "snd_mixahead \"";
    size_t pos = 0;
    while ((pos = text.find(key, pos)) != std::string::npos)
    {
        if (pos == 0 || text[pos - 1] == '\n' || text[pos - 1] == '\r')
        {
            break;
        }
        pos += key.size();
    }

    if (pos == std::string::npos)
    {
        return;
    }

    size_t valueStart = pos + key.size();
    size_t valueEnd = text.find('"', valueStart);
    if (valueEnd == std::string::npos || valueEnd - valueStart > 32)
    {
        return;
    }

    std::string value = text.substr(valueStart, valueEnd - valueStart);
    double current = atof(value.c_str());
    if (current >= 0.05)
    {
        return;
    }

    text.replace(valueStart, valueEnd - valueStart, "0.1");

    std::wstring temp = path + L".csgo_gc_tmp";
    f = nullptr;
    if (_wfopen_s(&f, temp.c_str(), L"wb") != 0 || !f)
    {
        return;
    }

    bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = (fclose(f) == 0) && ok;
    if (!ok || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
    {
        DeleteFileW(temp.c_str());
    }
}
#endif

static bool RestartWithParams(const std::wstring &add)
{
    wchar_t exePath[MAX_PATH];
    DWORD len = GetModuleFileNameW(nullptr, exePath, static_cast<DWORD>(std::size(exePath)));
    if (!len || len == std::size(exePath))
    {
        return false;
    }

    std::wstring cmd = GetCommandLineW();
    cmd += add;

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exePath, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi))
    {
        return false;
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nShowCmd)
{
    wchar_t baseDir[MAX_PATH];
    wchar_t modulePath[MAX_PATH];

    std::wstring missingParams = MissingParams(GetCommandLineW());
    if (!missingParams.empty())
    {
        if (RestartWithParams(missingParams))
        {
            return 0;
        }

        ErrorMessageBox(L"Could not restart the game with%ls:\n%ls", missingParams.c_str(), LastErrorString());
        return 1;
    }

#if !defined(DEDICATED)
    FixSoundMixAhead();
#endif

    DWORD baseDirLength = GetModuleFileNameW(nullptr, baseDir, std::size(baseDir));
    if (!baseDirLength || baseDirLength == std::size(baseDir))
    {
        ErrorMessageBox(L"GetModuleFileName failed:\n%ls", LastErrorString());
        return 1;
    }

    // rip off exe from the path
    wchar_t *slash = wcsrchr(baseDir, '\\');
    if (!slash)
    {
        slash = baseDir; // what the fuck
    }

    *slash = '\0';

    // add bin dir to PATH
    {
        // allocate this on the heap
        std::wstring replacePath;
        replacePath.reserve(2048);

        replacePath.append(baseDir);
        replacePath.append(L"\\bin\\" GC_LIB_DIR "\\;");

        const wchar_t *currentPath = _wgetenv(L"PATH");
        if (currentPath)
        {
            replacePath.append(currentPath);
        }

        _wputenv_s(L"PATH", replacePath.c_str());
    }

    _snwprintf_s(modulePath, std::size(modulePath), L"%ls\\bin\\" GC_LIB_DIR "\\" LAUNCHER_LIB GC_LIB_SUFFIX GC_LIB_EXTENSION, baseDir);
    void *LauncherMain = LoadModuleAndFindSymbol(modulePath, SYMBOL_NAME);
    if (!LauncherMain)
    {
        // LoadModuleAndFindSymbol told us why
        return 1;
    }

#if defined(DEDICATED)
    InstallGC(true);
#else
    InstallGC(false);
#endif

    if (UseNewLauncherMain(LauncherMain))
    {
        // this build: never claim a secure launch
        return static_cast<NewLauncherMain_t>(LauncherMain)(false, hInstance, hPrevInstance, lpCmdLine, nShowCmd);
    }
    else
    {
        return static_cast<OldLauncherMain_t>(LauncherMain)(hInstance, hPrevInstance, lpCmdLine, nShowCmd);
    }
}
