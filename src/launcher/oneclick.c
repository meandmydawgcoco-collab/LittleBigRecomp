/* The one-click programs of the download: "Build LittleBigPlanet.exe" and "Get Community Levels.exe". Each one opens a
 * console window and runs the script beside it, which can be read with any text editor. This is all they do: one program
 * under two names, which picks the script by its own name.
 *
 * Built by oneclick/make-zip.bat; nothing from the game is in it. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <conio.h>

#define LONG_PATH 4096

static int stop(const wchar_t *why)
{
    fwprintf(stderr, L"\n%ls\n\nPress any key to close.\n", why);
    _getwch();
    return 1;
}

/* what follows the program's own name on its command line, untouched, for the script */
static const wchar_t *arguments(void)
{
    const wchar_t *c = GetCommandLineW();
    int quoted = 0;
    for (; *c && (quoted || (*c != L' ' && *c != L'\t')); c++)
        if (*c == L'"') quoted = !quoted;
    while (*c == L' ' || *c == L'\t') c++;
    return c;
}

int wmain(void)
{
    static wchar_t self[LONG_PATH], script[LONG_PATH], shell[LONG_PATH], line[4 * LONG_PATH];
    DWORD n = GetModuleFileNameW(NULL, self, LONG_PATH);
    if (!n || n >= LONG_PATH) return stop(L"This program's folder has too long a name. Put it somewhere shorter.");
    wchar_t *name = wcsrchr(self, L'\\');
    int levels = name && (wcsstr(name, L"Level") || wcsstr(name, L"level"));
    *name = 0;
    _snwprintf_s(script, LONG_PATH, _TRUNCATE, L"%ls\\%ls", self, levels ? L"get-levels.ps1" : L"build-lbp.ps1");
    if (GetFileAttributesW(script) == INVALID_FILE_ATTRIBUTES)
        return stop(L"The other files of the download aren't beside this program.\n"
                    L"Right-click the zip, choose \"Extract All\", and start this from the new folder.");
    /* Windows' own PowerShell by its full path, never one that happens to be in this folder */
    n = GetSystemDirectoryW(shell, LONG_PATH);
    if (!n || n >= LONG_PATH) return stop(L"Windows' folder wasn't found.");
    wcscat_s(shell, LONG_PATH, L"\\WindowsPowerShell\\v1.0\\powershell.exe");
    _snwprintf_s(line, 4 * LONG_PATH, _TRUNCATE, L"\"%ls\" -NoProfile -ExecutionPolicy Bypass -File \"%ls\" %ls", shell, script, arguments());

    STARTUPINFOW start = {sizeof start};
    PROCESS_INFORMATION made;
    if (!CreateProcessW(shell, line, NULL, NULL, TRUE, 0, NULL, self, &start, &made))
        return stop(L"Windows PowerShell couldn't be started.");
    DWORD code = 1;
    WaitForSingleObject(made.hProcess, INFINITE);
    GetExitCodeProcess(made.hProcess, &code);
    CloseHandle(made.hThread);
    CloseHandle(made.hProcess);
    return (int)code;
}
