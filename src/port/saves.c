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
/* The same with POSIX calls (the PS5, where the game's folder is the current one). */
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef LBP_PS5
#define BACKUPS "/app0/backups"   /* no app may change its folder there */
#else
#define BACKUPS "backups"
#endif
static const char* const k_marker = BACKUPS "/restore-at-start";

static const struct { const char* name; const char* place; } k_parts[] = {
    { "save",  "home/00000001/savedata/BCES00141" },
    { "quick", "game/BCES00141/USRDIR/output/quick" },
};

static void part_dir(char* out, size_t n, int part)
{
    const char* root = getenv("PS3_VFS_ROOT");
    snprintf(out, n, "%s/%s", root && *root ? root : "hdd", k_parts[part].place);
}
static int there(const char* path) { struct stat st; return stat(path, &st) == 0; }

static int copy_file(const char* from, const char* to)
{
    FILE* a = fopen(from, "rb");
    FILE* b = a ? fopen(to, "wb") : NULL;
    int ok = a && b;
    static char buf[1 << 16];
    size_t n;
    while (ok && (n = fread(buf, 1, sizeof buf, a)) > 0) ok = fwrite(buf, 1, n, b) == n;
    if (a) fclose(a);
    if (b && fclose(b)) ok = 0;
    return ok;
}

/* every file, or 0 with `to` as far as it got */
static int copy_files(const char* from, const char* to)
{
    char path[1024], dest[1024];
    DIR* d = opendir(from);
    int n = 0;
    if (!d) return 0;
    mkdir(to, 0777);
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        struct stat st;
        snprintf(path, sizeof path, "%s/%s", from, e->d_name);
        if (stat(path, &st) != 0 || S_ISDIR(st.st_mode)) continue;
        snprintf(dest, sizeof dest, "%s/%s", to, e->d_name);
        if (!copy_file(path, dest)) { closedir(d); return 0; }
        n++;
    }
    closedir(d);
    return n;
}

static int newest(void)
{
    int best = 0;
    DIR* d = opendir(BACKUPS);
    if (!d) return 0;
    struct dirent* e;
    while ((e = readdir(d)) != NULL) {
        char path[300];
        struct stat st;
        const int n = atoi(e->d_name);
        snprintf(path, sizeof path, BACKUPS "/%s", e->d_name);
        if (n > best && stat(path, &st) == 0 && S_ISDIR(st.st_mode)) best = n;
    }
    closedir(d);
    return best;
}

int lbp_save_backup(void)
{
    char from[1024], to[64];
    const int n = newest() + 1;
    int files = 0;
    part_dir(from, sizeof from, 0);
    if (!there(from)) return 0;
    mkdir(BACKUPS, 0777);
    snprintf(to, sizeof to, BACKUPS "/%d", n);
    mkdir(to, 0777);
    for (int i = 0; i < 2; i++) {
        part_dir(from, sizeof from, i);
        if (!there(from)) continue;
        snprintf(to, sizeof to, BACKUPS "/%d/%s", n, k_parts[i].name);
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
    unlink(k_marker);
    char to[1024], from[64];
    snprintf(from, sizeof from, BACKUPS "/%d/save", n);
    if (n < 1 || !there(from)) return;
    if (!lbp_save_backup()) { fprintf(stderr, "[port] the save couldn't be backed up, so it stays\n"); return; }
    int ok = 1;
    for (int i = 0; i < 2; i++) {
        snprintf(from, sizeof from, BACKUPS "/%d/%s", n, k_parts[i].name);
        part_dir(to, sizeof to, i);
        if (there(from) && !copy_files(from, to)) ok = 0;
    }
    fprintf(stderr, "[port] backup %d of the save %s\n", n, ok ? "brought back" : "could NOT be brought back");
}
#endif
