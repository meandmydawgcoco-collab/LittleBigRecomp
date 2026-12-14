/* "Unlock all items" (1.30). The profile is changed on disk before the game reads
 * it, by tools\java\LbpUnlock (built on ennuo's Craftworld Toolkit library):
 * "add" puts every Popit item the game ships with into the inventory and lists
 * what it added beside the profile; "remove" takes exactly those out again. Story
 * progress and prize-bubble counts aren't touched. The first change keeps a copy
 * of the profile as it was (littlefartN.before-unlock). */
#include "unlock.h"
#include "settings.h"
#ifdef _WIN32
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* the folder with tools\ in it: the game is <top>\v130\build\LittleBigRecomp.exe */
static int top_folder(char* out, size_t n)
{
    char exe[MAX_PATH];
    if (!GetModuleFileNameA(NULL, exe, sizeof exe)) return 0;
    for (int up = 0; up < 3; up++) { char* s = strrchr(exe, '\\'); if (!s) return 0; *s = 0; }
    snprintf(out, n, "%s", exe);
    return 1;
}

/* the newest littlefart in the 1.30 profile folder */
static int newest_profile(const char* dir, char* out, size_t n)
{
    char pat[MAX_PATH];
    snprintf(pat, sizeof pat, "%s\\littlefart*", dir);
    WIN32_FIND_DATAA f;
    HANDLE h = FindFirstFileA(pat, &f);
    if (h == INVALID_HANDLE_VALUE) return 0;
    FILETIME best = { 0 };
    int found = 0;
    do {
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (strchr(f.cFileName, '.')) continue;   /* our copies */
        if (!found || CompareFileTime(&f.ftLastWriteTime, &best) > 0) {
            best = f.ftLastWriteTime;
            snprintf(out, n, "%s\\%s", dir, f.cFileName);
            found = 1;
        }
    } while (FindNextFileA(h, &f));
    FindClose(h);
    return found;
}

static int run(char* cmd)
{
    STARTUPINFOA si = { sizeof si };
    PROCESS_INFORMATION pi;
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) return -1;
    DWORD code = 1;
    if (WaitForSingleObject(pi.hProcess, 180000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)code;
}

void lbp_unlock_at_start(void)
{
    /* Not getenv: boot_main.cpp's remembers the first answer, and a community
     * level (community.c, called after this) points both roots at its own world. */
    char hdd_buf[MAX_PATH], vfs_buf[MAX_PATH];
    const DWORD gh = GetEnvironmentVariableA("PS3_HDD0_ROOT", hdd_buf, sizeof hdd_buf);
    const DWORD gv = GetEnvironmentVariableA("PS3_VFS_ROOT", vfs_buf, sizeof vfs_buf);
    const char* hdd = gh && gh < sizeof hdd_buf ? hdd_buf : NULL;
    const char* vfs = gv && gv < sizeof vfs_buf ? vfs_buf : NULL;
    char top[MAX_PATH], dir[MAX_PATH], prof[MAX_PATH], list[MAX_PATH], java[MAX_PATH], cp[2 * MAX_PATH];
    if (!hdd || !vfs || !top_folder(top, sizeof top)) return;
    snprintf(dir, sizeof dir, "%s\\game\\BCES00141_USER1\\USRDIR", hdd);
    snprintf(list, sizeof list, "%s\\game\\BCES00141_USER1\\unlock-all-added.txt", hdd);
    const int want = lbp_setting(LBP_UNLOCK_ALL) != 0;
    const int have = GetFileAttributesA(list) != INVALID_FILE_ATTRIBUTES;
    if (want == have) return;
    if (!newest_profile(dir, prof, sizeof prof)) {
        fprintf(stderr, "[unlock] no profile yet in %s: it's made on the first start\n", dir);
        return;
    }
    snprintf(java, sizeof java, "%s\\tools\\java\\jdk\\jdk-21.0.13.1+2\\bin\\java.exe", top);
    if (GetFileAttributesA(java) == INVALID_FILE_ATTRIBUTES) { fprintf(stderr, "[unlock] Java isn't at %s\n", java); return; }
    snprintf(cp, sizeof cp, "%s\\tools\\java\\toolkit\\toolkit-0.1.jar;%s\\tools\\java\\classes", top, top);
    char keep[MAX_PATH];
    snprintf(keep, sizeof keep, "%s.before-unlock", prof);
    if (want && GetFileAttributesA(keep) == INVALID_FILE_ATTRIBUTES) CopyFileA(prof, keep, TRUE);
    static char cmd[8192];
    if (want)
        snprintf(cmd, sizeof cmd, "\"%s\" -cp \"%s\" LbpUnlock add \"%s\" \"%s\" \"%s\\PS3_GAME\\USRDIR\" \"%s\\game\\BCES00141\\USRDIR\"",
                 java, cp, prof, list, vfs, hdd);
    else
        snprintf(cmd, sizeof cmd, "\"%s\" -cp \"%s\" LbpUnlock remove \"%s\" \"%s\"", java, cp, prof, list);
    const int r = run(cmd);
    fprintf(stderr, "[unlock] %s %s: %s\n", want ? "added every item to" : "took the added items out of", prof, r == 0 ? "done" : "FAILED");
}
#else
void lbp_unlock_at_start(void) {}
#endif
