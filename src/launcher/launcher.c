/* "Play LittleBigPlanet.exe": starts the port without a console, keeps what it
 * says in run\last-run.log, and says in words what is missing. No game code. */
#include <windows.h>
#include <shlobj.h>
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

/* RPCS3's own setting for where its system files are (config/vfs.yml, vfs.yml in older ones), its
 * "/dev_flash/:" line; "$(EmulatorDir)" is RPCS3's folder. 1 and the folder in out when it's there */
static int from_vfs(const wchar_t* rpcs3, wchar_t* out)
{
    static const wchar_t* const names[] = { L"config\\vfs.yml", L"vfs.yml" };
    for (int i = 0; i < 2; i++) {
        wchar_t path[MAX_PATH * 3];
        swprintf(path, MAX_PATH * 3, L"%ls\\%ls", rpcs3, names[i]);
        FILE* f = _wfopen(path, L"rb");
        if (!f) continue;
        char line[MAX_PATH * 3];
        while (fgets(line, sizeof line, f)) {
            char* at = line;
            while (*at == ' ' || *at == '\t' || *at == '"' || *at == '\'') at++;
            if (strncmp(at, "/dev_flash/", 11)) continue;
            at += 11;
            while (*at == '"' || *at == '\'' || *at == ':' || *at == ' ' || *at == '\t') at++;
            char* end = at + strlen(at);
            while (end > at && (end[-1] == '\r' || end[-1] == '\n' || end[-1] == ' ' || end[-1] == '"' || end[-1] == '\'' || end[-1] == '/' || end[-1] == '\\')) *--end = 0;
            if (!*at) continue;
            wchar_t value[MAX_PATH * 2];
            if (!MultiByteToWideChar(CP_UTF8, 0, at, -1, value, MAX_PATH * 2)) continue;
            if (!wcsncmp(value, L"$(EmulatorDir)", 14)) {
                const wchar_t* rest = value + 14;
                while (*rest == L'/' || *rest == L'\\') rest++;
                swprintf(out, MAX_PATH * 3, L"%ls\\%ls", rpcs3, rest);
            } else wcscpy(out, value);
            for (wchar_t* c = out; *c; c++) if (*c == L'/') *c = L'\\';
            if (exists(out)) { fclose(f); return 1; }
        }
        fclose(f);
    }
    return 0;
}

/* a folder someone named: dev_flash itself, or RPCS3's folder (its setting first, then its dev_flash) */
static int flash_in(const wchar_t* folder, wchar_t* out)
{
    size_t n = wcslen(folder);
    if (n >= 9 && !_wcsicmp(folder + n - 9, L"dev_flash") && exists(folder)) { wcscpy(out, folder); return 1; }
    if (from_vfs(folder, out)) return 1;
    swprintf(out, MAX_PATH * 3, L"%ls\\dev_flash", folder);
    return exists(out);
}

/* every rpcs3* folder in place */
static int flash_under(const wchar_t* place, wchar_t* out)
{
    wchar_t pattern[MAX_PATH * 3], folder[MAX_PATH * 3];
    swprintf(pattern, MAX_PATH * 3, L"%ls\\rpcs3*", place);
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(pattern, &f);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int found = 0;
    do {
        if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        swprintf(folder, MAX_PATH * 3, L"%ls\\%ls", place, f.cFileName);
        found = flash_in(folder, out);
    } while (!found && FindNextFileW(h, &f));
    FindClose(h);
    return found;
}

/* the folder picked once, kept in firmware.txt next to the game (UTF-8) */
static int remembered(wchar_t* out)
{
    char line[MAX_PATH * 3] = { 0 };
    FILE* f = _wfopen(under(L"firmware.txt"), L"rb");
    if (!f) return 0;
    fgets(line, sizeof line, f);
    fclose(f);
    line[strcspn(line, "\r\n")] = 0;
    wchar_t folder[MAX_PATH * 2];
    return *line && MultiByteToWideChar(CP_UTF8, 0, line, -1, folder, MAX_PATH * 2) && flash_in(folder, out);
}

/* asked once when it's nowhere else: a folder picker for RPCS3's folder, kept in firmware.txt */
static int ask_firmware(wchar_t* out)
{
    MessageBoxW(NULL, L"The PS3 system files weren't found.\n\nNext, pick your RPCS3 folder (the one with rpcs3.exe in it), "
                      L"where you installed the PS3 firmware (File > Install Firmware). It's remembered for next time.",
                L"LittleBigPlanet", MB_OK | MB_ICONINFORMATION);
    BROWSEINFOW pick = { 0 };
    wchar_t name[MAX_PATH];
    pick.pszDisplayName = name;
    pick.lpszTitle = L"Your RPCS3 folder (with the PS3 firmware installed)";
    pick.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    PIDLIST_ABSOLUTE chosen = SHBrowseForFolderW(&pick);
    wchar_t folder[MAX_PATH * 2] = { 0 };
    int ok = chosen && SHGetPathFromIDListW(chosen, folder);
    if (chosen) CoTaskMemFree((LPVOID)chosen);
    if (!ok || !flash_in(folder, out)) return 0;
    char utf8[MAX_PATH * 6];
    if (WideCharToMultiByte(CP_UTF8, 0, folder, -1, utf8, sizeof utf8, NULL, NULL)) {
        FILE* f = _wfopen(under(L"firmware.txt"), L"wb");
        if (f) { fputs(utf8, f); fputs("\n", f); fclose(f); }
    }
    return 1;
}

/* A link (junction) whose folder was moved or renamed: the link is still there, what it points at isn't. */
static int dangling(const wchar_t* link, const wchar_t* inside)
{
    wchar_t p[MAX_PATH * 3];
    swprintf(p, MAX_PATH * 3, L"%ls\\%ls", link, inside);
    return exists(link) && !exists(p);
}

/* an extracted LittleBigPlanet disc (the European one this is built from), by the ID in its PARAM.SFO */
static int is_disc(const wchar_t* folder)
{
    wchar_t p[MAX_PATH * 3];
    char data[8192];
    swprintf(p, MAX_PATH * 3, L"%ls\\PS3_GAME\\PARAM.SFO", folder);
    FILE* f = _wfopen(p, L"rb");
    if (!f) return 0;
    size_t n = fread(data, 1, sizeof data, f);
    fclose(f);
    for (size_t i = 0; i + 9 <= n; i++) if (!memcmp(data + i, "BCES00141", 9)) return 1;
    return 0;
}

/* place itself, or a folder right inside it */
static int disc_under(const wchar_t* place, wchar_t* out)
{
    if (is_disc(place)) { wcscpy(out, place); return 1; }
    wchar_t pattern[MAX_PATH * 3];
    swprintf(pattern, MAX_PATH * 3, L"%ls\\*", place);
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(pattern, &f);
    if (h == INVALID_HANDLE_VALUE) return 0;
    int found = 0;
    do {
        if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || f.cFileName[0] == L'.') continue;
        swprintf(out, MAX_PATH * 3, L"%ls\\%ls", place, f.cFileName);
        found = is_disc(out);
    } while (!found && FindNextFileW(h, &f));
    FindClose(h);
    return found;
}

/* the extracted disc moved along with the install, or in one of the usual places */
static int find_disc(const wchar_t* top, wchar_t* out)
{
    static const wchar_t* const home[] = { L"Downloads", L"Desktop", L"Documents" };
    wchar_t place[MAX_PATH * 2], user[MAX_PATH];
    wcscpy(place, top);
    for (int up = 0; up < 3; up++) {    /* beside this program, then the two folders above it */
        if (disc_under(place, out)) return 1;
        wchar_t* cut = wcsrchr(place, L'\\');
        if (!cut || wcslen(place) <= 3) break;
        *cut = 0;
        if (wcslen(place) == 2) wcscat(place, L"\\");
    }
    if (GetEnvironmentVariableW(L"USERPROFILE", user, MAX_PATH))
        for (int i = 0; i < 3; i++) {
            swprintf(place, MAX_PATH * 2, L"%ls\\%ls", user, home[i]);
            if (disc_under(place, out)) return 1;
        }
    return 0;
}

static int ask_disc(wchar_t* folder)
{
    BROWSEINFOW pick = { 0 };
    wchar_t name[MAX_PATH];
    pick.pszDisplayName = name;
    pick.lpszTitle = L"Your extracted LittleBigPlanet disc (the folder with PS3_GAME in it)";
    pick.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    PIDLIST_ABSOLUTE chosen = SHBrowseForFolderW(&pick);
    int ok = chosen && SHGetPathFromIDListW(chosen, folder);
    if (chosen) CoTaskMemFree((LPVOID)chosen);
    if (!ok) return 0;
    size_t n = wcslen(folder);   /* the PS3_GAME folder itself picked: its parent is the disc */
    if (n > 9 && !_wcsicmp(folder + n - 9, L"\\PS3_GAME")) folder[n - 9] = 0;
    return 1;
}

/* disc\PS3_GAME isn't there: the install or the extracted disc was moved, and the link points nowhere or was
 * lost on the way (moving to another drive can leave an empty folder, or nothing). Look for the disc nearby,
 * ask only when it isn't, and link to it again. 1 when disc\PS3_GAME is back. */
static int relink_disc(const wchar_t* top)
{
    wchar_t disc[MAX_PATH * 3], folder[MAX_PATH * 3] = { 0 };
    wcscpy(disc, under(L"disc"));
    if (!find_disc(top, folder)) {
        const wchar_t* why = L"Your extracted LittleBigPlanet disc is no longer where it was (its folder or this one was moved or renamed).";
        for (;;) {
            wchar_t text[1024];
            swprintf(text, 1024, L"%ls\n\nNext, pick the disc's folder where it is now (the one with PS3_GAME in it). "
                                 L"Your save and settings stay as they are.", why);
            if (MessageBoxW(NULL, text, L"LittleBigPlanet", MB_OKCANCEL | MB_ICONINFORMATION) != IDOK || !ask_disc(folder)) return 0;
            if (is_disc(folder)) break;
            why = L"That folder isn't the European LittleBigPlanet disc (BCES00141).";
        }
    }
    RemoveDirectoryW(disc);      /* only a link or an empty folder goes: what a link points at is untouched */
    wchar_t command[MAX_PATH * 8];
    swprintf(command, MAX_PATH * 8, L"cmd.exe /d /c mklink /J \"%ls\" \"%ls\"", disc, folder);
    STARTUPINFOW si = { .cb = sizeof si };
    PROCESS_INFORMATION pi;
    if (CreateProcessW(NULL, command, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        WaitForSingleObject(pi.hProcess, INFINITE);
        CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    }
    return exists(under(L"disc\\PS3_GAME"));
}

/* the PS3 system files RPCS3 unpacked from the console's official update: PS3_DEV_FLASH, dev_flash next to the
 * game, the folder picked before, RPCS3 in Downloads, Desktop or Documents, or at the top of any fixed drive
 * (portable RPCS3 is often D:\rpcs3-...), honouring RPCS3's own setting for where they are; else asked once */
static void find_firmware(const wchar_t* top)
{
    static const wchar_t* const home[] = { L"Downloads", L"Desktop", L"Documents" };
    wchar_t user[MAX_PATH], place[MAX_PATH * 2], found[MAX_PATH * 3];
    if (GetEnvironmentVariableW(L"PS3_DEV_FLASH", user, MAX_PATH)) return;
    if (exists(under(L"dev_flash\\sys"))) { SetEnvironmentVariableW(L"PS3_DEV_FLASH", under(L"dev_flash")); return; }
    /* where the one-click build links it: beside this program, a folder above the game */
    swprintf(place, MAX_PATH * 2, L"%ls\\dev_flash\\sys", top);
    if (exists(place)) { place[wcslen(place) - 4] = 0; SetEnvironmentVariableW(L"PS3_DEV_FLASH", place); return; }
    if (remembered(found)) { SetEnvironmentVariableW(L"PS3_DEV_FLASH", found); return; }
    if (GetEnvironmentVariableW(L"USERPROFILE", user, MAX_PATH)) {
        for (int i = 0; i < 3; i++) {
            swprintf(place, MAX_PATH * 2, L"%ls\\%ls", user, home[i]);
            if (flash_under(place, found)) { SetEnvironmentVariableW(L"PS3_DEV_FLASH", found); return; }
        }
    }
    DWORD drives = GetLogicalDrives();
    for (int d = 2; d < 26; d++) {
        if (!(drives & (1u << d))) continue;
        swprintf(place, MAX_PATH * 2, L"%lc:\\", L'A' + d);
        if (GetDriveTypeW(place) != DRIVE_FIXED) continue;
        place[2] = 0;
        if (flash_under(place, found)) { SetEnvironmentVariableW(L"PS3_DEV_FLASH", found); return; }
    }
    if (ask_firmware(found)) SetEnvironmentVariableW(L"PS3_DEV_FLASH", found);
}

/* the game's own window: shown, not owned by another */
typedef struct { DWORD pid; HWND found; } window_hunt;
static BOOL CALLBACK find_window(HWND h, LPARAM p)
{
    window_hunt* w = (window_hunt*)p;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid != w->pid || !IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
    w->found = h;
    return FALSE;
}

/* Windows lets only the program in front put another in front, and after the menu's Levels page restarts
 * the game that is nobody, so the new game stayed behind until clicked (#10). A key press makes this
 * program the one with the last input, which Windows accepts. Alt, as it does nothing in the game. */
static void bring_forward(DWORD pid)
{
    window_hunt w = { pid, NULL };
    EnumWindows(find_window, (LPARAM)&w);
    if (!w.found) return;
    keybd_event(VK_MENU, 0, 0, 0);
    SetForegroundWindow(w.found);
    keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
}

static DWORD run(wchar_t* command, HANDLE log)
{
    STARTUPINFOW si = { .cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES, .hStdOutput = log, .hStdError = log };
    PROCESS_INFORMATION pi;
    DWORD code = 1;
    if (!CreateProcessW(NULL, command, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, s_root, &si, &pi)) return 1;
    AllowSetForegroundWindow(pi.dwProcessId);
    /* up to a minute for the game's window to open, then it's brought to the front once */
    for (int waited = 0; waited < 60000 && WaitForSingleObject(pi.hProcess, 250) == WAIT_TIMEOUT; waited += 250) {
        window_hunt w = { pi.dwProcessId, NULL };
        EnumWindows(find_window, (LPARAM)&w);
        if (!w.found) continue;
        Sleep(500);     /* the game sets up its full screen right after the window opens */
        if (GetForegroundWindow() != w.found) bring_forward(pi.dwProcessId);
        break;
    }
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
    if (!exists(under(L"game\\EBOOT.elf")))
        return stop(L"The game's program (game\\EBOOT.elf) is missing from this folder. Run \"Build LittleBigPlanet\" again to add it: it keeps what's already done.");
    if (!updated && !exists(under(L"disc\\PS3_GAME")) && !relink_disc(top))
        return stop(L"The game needs your extracted LittleBigPlanet disc (the folder with PS3_GAME in it) to start. Start it again when you know where that is.");
    SECURITY_ATTRIBUTES share = { sizeof share, NULL, TRUE };
    wchar_t command[MAX_PATH * 8];
    CreateDirectoryW(under(L"run"), NULL);
    if (!updated) CreateDirectoryW(under(L"hdd"), NULL);
    if (!updated && dangling(under(L"hdd\\PS3_GAME"), L"PARAM.SFO"))
        RemoveDirectoryW(under(L"hdd\\PS3_GAME"));   /* made before the game folder moved: link it again */
    if (!updated && !exists(under(L"hdd\\PS3_GAME"))) {
        swprintf(command, MAX_PATH * 8, L"cmd.exe /d /c mklink /J \"%ls\" \"%ls\"", under(L"hdd\\PS3_GAME"), under(L"disc\\PS3_GAME"));
        run(command, NULL);
    }
    if (!updated) SetEnvironmentVariableW(L"PS3_VFS_ROOT", under(L"hdd"));
    /* every texture's whole data is checked for changes each frame: the faster sampled check misses some
     * of LittleBigPlanet's texture updates, and they blink (#4). PS3RECOMP_ENG_TEXHASH_FULL=0 turns it off. */
    if (!GetEnvironmentVariableW(L"PS3RECOMP_ENG_TEXHASH_FULL", command, 2) && GetLastError() == ERROR_ENVVAR_NOT_FOUND)
        SetEnvironmentVariableW(L"PS3RECOMP_ENG_TEXHASH_FULL", L"1");
    find_firmware(top);
    if (!GetEnvironmentVariableW(L"PS3_DEV_FLASH", command, 2) && GetLastError() == ERROR_ENVVAR_NOT_FOUND)
        return stop(L"The PS3 system files are missing. Install the PS3 firmware in RPCS3 once (File > Install Firmware), then start this again and pick RPCS3's folder.");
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
