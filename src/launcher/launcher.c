/* "Play LittleBigPlanet.exe": starts the port without a console, keeps what it
 * says in run\last-run.log, and says in words what is missing. No game code. */
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include <string.h>

static wchar_t s_root[MAX_PATH * 2];

static int exists(const wchar_t* p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }
static wchar_t* under(const wchar_t* name)
{
    static wchar_t out[4][MAX_PATH * 3];
    static int n;
    n = (n + 1) % 4;
    swprintf(out[n], MAX_PATH * 3, L"%ls\\%ls", s_root, name);
    return out[n];
}
static int stop(const wchar_t* text)
{
    MessageBoxW(NULL, text, L"LittleBigPlanet", MB_OK | MB_ICONINFORMATION);
    return 1;
}

/* the PS3 system files RPCS3 unpacked from the console's official update */
static void find_firmware(void)
{
    static const wchar_t* const home[] = { L"Downloads", L"Desktop", L"Documents" };
    wchar_t user[MAX_PATH], place[MAX_PATH * 2], found[MAX_PATH * 3];
    if (GetEnvironmentVariableW(L"PS3_DEV_FLASH", user, MAX_PATH)) return;
    if (exists(under(L"dev_flash"))) { SetEnvironmentVariableW(L"PS3_DEV_FLASH", under(L"dev_flash")); return; }
    if (!GetEnvironmentVariableW(L"USERPROFILE", user, MAX_PATH)) return;
    for (int i = 0; i < 4; i++) {
        if (i < 3) swprintf(place, MAX_PATH * 2, L"%ls\\%ls", user, home[i]);
        else wcscpy(place, L"C:");
        swprintf(found, MAX_PATH * 3, L"%ls\\rpcs3*", place);
        WIN32_FIND_DATAW f;
        HANDLE h = FindFirstFileW(found, &f);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            swprintf(found, MAX_PATH * 3, L"%ls\\%ls\\dev_flash", place, f.cFileName);
            if (exists(found)) {
                SetEnvironmentVariableW(L"PS3_DEV_FLASH", found);
                FindClose(h);
                return;
            }
        } while (FindNextFileW(h, &f));
        FindClose(h);
    }
}

static DWORD run(wchar_t* command, HANDLE log)
{
    STARTUPINFOW si = { .cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES, .hStdOutput = log, .hStdError = log };
    PROCESS_INFORMATION pi;
    DWORD code = 1;
    if (!CreateProcessW(NULL, command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, s_root, &si, &pi)) return 1;
    AllowSetForegroundWindow(pi.dwProcessId);
    WaitForSingleObject(pi.hProcess, INFINITE);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}

int WINAPI wWinMain(HINSTANCE a, HINSTANCE b, PWSTR args, int show)
{
    (void)a; (void)b; (void)show;
    CreateMutexW(NULL, FALSE, L"LittleBigRecompLauncher");
    if (GetLastError() == ERROR_ALREADY_EXISTS) return stop(L"LittleBigPlanet is already running.");
    GetModuleFileNameW(NULL, s_root, MAX_PATH);
    *wcsrchr(s_root, L'\\') = 0;
    /* version.txt (the menu's Game page writes it): "1.30" plays the game as updated */
    wchar_t top[MAX_PATH * 2];
    wcscpy(top, s_root);
    int updated = 0;
    {
        char v[8] = { 0 };
        FILE* f = _wfopen(under(L"version.txt"), L"rb");
        if (f) { fread(v, 1, sizeof v - 1, f); fclose(f); }
        updated = !strncmp(v, "1.30", 4) && exists(under(L"v130\\build\\LittleBigRecomp.exe")) && exists(under(L"hdd130"));
    }
    if (updated) {
        wchar_t hdd[MAX_PATH * 3];
        swprintf(hdd, MAX_PATH * 3, L"%ls\\hdd130", top);
        wcscat(s_root, L"\\v130");
        SetEnvironmentVariableW(L"PS3_VFS_ROOT", hdd);
        SetEnvironmentVariableW(L"PS3_HDD0_ROOT", hdd);
        SetEnvironmentVariableW(L"PS3_GAME_PATCH", L"1");
    }
    if (!updated && !exists(under(L"build\\LittleBigRecomp.exe")) && exists(under(L"LittleBigRecomp"))) wcscat(s_root, L"\\LittleBigRecomp");
    if (!exists(under(L"build\\LittleBigRecomp.exe")))
        return stop(L"The game hasn't been built yet. See README.md for how to build it from your own copy.");
    if (!exists(under(L"game\\EBOOT.elf")) || (!updated && !exists(under(L"disc\\PS3_GAME"))))
        return stop(L"Your own copy of the game is missing. See README.md for how to add it.");
    SECURITY_ATTRIBUTES share = { sizeof share, NULL, TRUE };
    wchar_t command[MAX_PATH * 8];
    CreateDirectoryW(under(L"run"), NULL);
    if (!updated) CreateDirectoryW(under(L"hdd"), NULL);
    if (!updated && !exists(under(L"hdd\\PS3_GAME"))) {
        swprintf(command, MAX_PATH * 8, L"cmd.exe /d /c mklink /J \"%ls\" \"%ls\"", under(L"hdd\\PS3_GAME"), under(L"disc\\PS3_GAME"));
        run(command, NULL);
    }
    if (!updated) SetEnvironmentVariableW(L"PS3_VFS_ROOT", under(L"hdd"));
    find_firmware();
    if (!GetEnvironmentVariableW(L"PS3_DEV_FLASH", command, 2) && GetLastError() == ERROR_ENVVAR_NOT_FOUND)
        return stop(L"The PS3 system files are missing. Install the PS3 firmware in RPCS3 once; this finds it there.");
    HANDLE log = CreateFileW(under(L"run\\last-run.log"), GENERIC_WRITE, FILE_SHARE_READ, &share, CREATE_ALWAYS, 0, NULL);
    swprintf(command, MAX_PATH * 8, L"\"%ls\" \"%ls\" %ls", under(L"build\\LittleBigRecomp.exe"), under(L"game\\EBOOT.elf"), args);
    DWORD code;
    DeleteFileW(under(L"levels\\next.txt"));
    /* the menu's Levels page leaves this when it closes the game to start it again */
    do code = run(command, log); while (code < 0xC0000000u && exists(under(L"levels\\next.txt")));
    CloseHandle(log);
    if (code >= 0xC0000000u) {
        swprintf(command, MAX_PATH * 8, L"The game stopped because of an error (%08lX).\n\nYour save is safe as of the last time the game saved. "
                                        L"What happened is in:\n%ls", code, under(L"run\\last-run.log"));
        return stop(command);
    }
    return 0;
}
