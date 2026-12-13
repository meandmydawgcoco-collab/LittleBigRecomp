/* The game keeps its save in two places: the console's save folder, written now
 * and then, and small quick saves after everything that happens; it starts from
 * the newer. A backup has both, in backups/<number>. Bringing one back first
 * backs up what it replaces, and only happens before the game opens anything. */
#include "saves.h"
#ifdef _WIN32
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static const char* const k_marker = "backups\\restore-at-start";

static const struct { const char* name; const char* place; } k_parts[] = {
    { "save",  "home\\00000001\\savedata\\BCES00141" },
    { "quick", "game\\BCES00141\\USRDIR\\output\\quick" },
};

static void part_dir(char* out, size_t n, int part)
{
    const char* root = getenv("PS3_VFS_ROOT");
    snprintf(out, n, "%s\\%s", root && *root ? root : "hdd", k_parts[part].place);
}
static int there(const char* path) { return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES; }

/* every file, or 0 with `to` as far as it got */
static int copy_files(const char* from, const char* to)
{
    char path[1024], dest[1024];
    WIN32_FIND_DATAA f;
    int n = 0;
    snprintf(path, sizeof path, "%s\\*", from);
    HANDLE h = FindFirstFileA(path, &f);
    if (h == INVALID_HANDLE_VALUE) return 0;
    CreateDirectoryA(to, NULL);
    do {
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        snprintf(path, sizeof path, "%s\\%s", from, f.cFileName);
        snprintf(dest, sizeof dest, "%s\\%s", to, f.cFileName);
        if (!CopyFileA(path, dest, FALSE)) { FindClose(h); return 0; }
        n++;
    } while (FindNextFileA(h, &f));
    FindClose(h);
    return n;
}

static int newest(void)
{
    WIN32_FIND_DATAA f;
    int best = 0;
    HANDLE h = FindFirstFileA("backups\\*", &f);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        const int n = atoi(f.cFileName);
        if ((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && n > best) best = n;
    } while (FindNextFileA(h, &f));
    FindClose(h);
    return best;
}

int lbp_save_backup(void)
{
    char from[1024], to[64];
    const int n = newest() + 1;
    int files = 0;
    part_dir(from, sizeof from, 0);
    if (!there(from)) return 0;
    CreateDirectoryA("backups", NULL);
    snprintf(to, sizeof to, "backups\\%d", n);
    CreateDirectoryA(to, NULL);
    for (int i = 0; i < 2; i++) {
        part_dir(from, sizeof from, i);
        if (!there(from)) continue;
        snprintf(to, sizeof to, "backups\\%d\\%s", n, k_parts[i].name);
        const int c = copy_files(from, to);
        if (!c) return 0;
        files += c;
    }
    return files ? n : 0;
}

int lbp_save_restore_next_start(void)
{
    const int n = newest();
    FILE* f = n ? fopen(k_marker, "w") : NULL;
    if (!f) return 0;
    fprintf(f, "%d\n", n);
    return fclose(f) == 0;
}

void lbp_save_at_start(void)
{
    FILE* f = fopen(k_marker, "r");
    if (!f) return;
    int n = 0;
    if (fscanf(f, "%d", &n) != 1) n = 0;
    fclose(f);
    DeleteFileA(k_marker);
    char to[1024], from[64];
    snprintf(from, sizeof from, "backups\\%d\\save", n);
    if (n < 1 || !there(from)) return;
    if (!lbp_save_backup()) { fprintf(stderr, "[port] the save couldn't be backed up, so it stays\n"); return; }
    int ok = 1;
    for (int i = 0; i < 2; i++) {
        snprintf(from, sizeof from, "backups\\%d\\%s", n, k_parts[i].name);
        part_dir(to, sizeof to, i);
        if (there(from) && !copy_files(from, to)) ok = 0;
    }
    fprintf(stderr, "[port] backup %d of the save %s\n", n, ok ? "brought back" : "could NOT be brought back");
}
#else
int  lbp_save_backup(void) { return 0; }
int  lbp_save_restore_next_start(void) { return 0; }
void lbp_save_at_start(void) { }
#endif
