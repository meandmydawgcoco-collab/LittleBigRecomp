/* Levels other players made, one at a time, from the copy of the game's level
 * server that archive.org keeps (items dry23r0 to dry23rf). Each of its files
 * is asked for by itself, out of the zip it is in: a level is usually well
 * under a megabyte. tools/levellist.py makes the list, levels/list.tsv.
 *
 * The disc's version reads formats up to 0x23D, which is what players published
 * until the first weeks of 2009. A newer level is refused, not tried.
 *
 * A level is played in place of First Steps, in a world of its own
 * (levels/world): a data.farc with the level's files added, a
 * blurayguids.map whose First Steps is the level, and a copy of the save, so
 * nothing done there reaches the story. It is made while the game starts,
 * before anything is open, and only lasts for that start. */
#include "community.h"
#if defined(_WIN32) || defined(LBP_PS5)
#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
#else
#include "../../ps5/community_ps5.h"   /* the PS5: its own files, SHA-1 and HTTPS */
#include "ps3emu/host_options.h"
#endif
#include <stdint.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef LBP_V130
#define NEWEST      0x272u          /* the game as updated to 1.30 */
#define LIST        "levels\\list130.tsv"
#else
#define NEWEST      0x23Du
#define LIST        "levels\\list.tsv"
#endif
#define FIRST_STEPS 26374u
#define MAX_FILES   4096

static uint32_t be(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static void put_be(uint8_t* p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static int there(const char* path) { return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES; }

static uint8_t* load(const char* path, size_t* size)
{
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t* b = n >= 0 ? (uint8_t*)malloc((size_t)n + 1) : NULL;
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    if (b) { b[n] = 0; *size = (size_t)n; }
    return b;
}

/* ---- the list ----------------------------------------------------------- */

static lbp_level* s_all;
static int *s_found, s_n_all = -1, s_n_found;

static void load_list(void)
{
    if (s_n_all >= 0) return;
    s_n_all = 0;
    size_t size = 0;
    char* t = (char*)load(LIST, &size);   /* stays: the levels point into it */
    if (!t) return;
    int lines = 0;
    for (size_t i = 0; i < size; i++) lines += t[i] == '\n';
    s_all = (lbp_level*)calloc((size_t)lines + 1, sizeof *s_all);
    s_found = (int*)malloc(((size_t)lines + 1) * sizeof *s_found);
    if (!s_all || !s_found) return;
    for (char* p = t; p && *p; ) {
        char *f[6], *end = strchr(p, '\n');
        int n = 0;
        if (end) *end = 0;
        for (char* q = p; q && n < 6; ) { f[n++] = q; q = strchr(q, '\t'); if (q) *q++ = 0; }
        if (n == 6 && strlen(f[0]) == 40 && strspn(f[0], "0123456789abcdef") == 40) {
            lbp_level* lv = &s_all[s_n_all];
            lv->root = f[0]; lv->hearts = atoi(f[1]); lv->plays = atoi(f[2]);
            lv->name = f[3]; lv->author = f[4]; lv->about = f[5];
            s_found[s_n_all] = s_n_all;
            s_n_all++;
        }
        p = end ? end + 1 : NULL;
    }
    s_n_found = s_n_all;
}

static int has(const char* text, const char* word, size_t n)
{
    for (; *text; text++) if (!_strnicmp(text, word, n)) return 1;
    return 0;
}

void lbp_levels_search(const char* words)
{
    load_list();
    s_n_found = 0;
    for (int i = 0; i < s_n_all; i++) {
        const char* w = words;
        int ok = 1;
        while (ok && *w) {
            while (*w == ' ') w++;
            const size_t n = strcspn(w, " ");
            if (n) ok = has(s_all[i].name, w, n) || has(s_all[i].author, w, n);
            w += n;
        }
        if (ok) s_found[s_n_found++] = i;
    }
}
int lbp_levels_count(void) { load_list(); return s_n_found; }
const lbp_level* lbp_levels_at(int i) { return i >= 0 && i < lbp_levels_count() ? &s_all[s_found[i]] : NULL; }

/* ---- fetching ----------------------------------------------------------- */

static volatile LONG s_state;
static wchar_t s_say[160];
static char s_ready[41];

#ifdef LBP_PS5
static int sha1(const uint8_t* b, size_t n, uint8_t out[20]) { return lbp_sha1(b, n, out); }
#else
static int sha1(const uint8_t* b, size_t n, uint8_t out[20])
{
    BCRYPT_ALG_HANDLE a;
    if (BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA1_ALGORITHM, NULL, 0)) return 0;
    const int ok = !BCryptHash(a, NULL, 0, (PUCHAR)b, (ULONG)n, out, 20);
    BCryptCloseAlgorithmProvider(a, 0);
    return ok;
}
#endif
static void hex(const uint8_t* b, char out[41]) { for (int i = 0; i < 20; i++) sprintf(out + 2 * i, "%02x", b[i]); }

#ifdef LBP_PS5
static uint8_t* ask(HINTERNET net, const char* h, size_t* size, int* code)
{
    char url[200];
    snprintf(url, sizeof url, "https://archive.org/download/dry23r%.1s/dry%.2s.zip/%.2s%%2F%.2s%%2F%s", h, h, h, h + 2, h);
    return lbp_http_get(net, url, size, code);
}
#else
static uint8_t* ask(HINTERNET net, const char* h, size_t* size, int* code)
{
    wchar_t path[200];
    uint8_t* b = NULL;
    DWORD status = 0, len = sizeof status, got;
    swprintf(path, 200, L"/download/dry23r%.1hs/dry%.2hs.zip/%.2hs%%2F%.2hs%%2F%hs", h, h, h, h + 2, h);
    HINTERNET c = WinHttpConnect(net, L"archive.org", INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, NULL, NULL, NULL, WINHTTP_FLAG_SECURE | WINHTTP_FLAG_ESCAPE_DISABLE) : NULL;
    *size = 0; *code = 0;
    if (r && WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0) && WinHttpReceiveResponse(r, NULL) &&
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &len, NULL)) {
        *code = (int)status;
        size_t room = 0;
        if (status == 200 || status == 503)      /* 503: gone() reads why */
            for (;;) {
                if (room - *size < 65536) {
                    uint8_t* more = room < (64u << 20) ? (uint8_t*)realloc(b, room = room * 2 + 262144) : NULL;
                    if (!more) { free(b); b = NULL; break; }
                    b = more;
                }
                if (!WinHttpReadData(r, b + *size, 65536, &got)) { free(b); b = NULL; break; }
                if (!got) break;
                *size += got;
            }
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    return b;
}
#endif

/* A file that isn't in the archive's zip: archive.org says 503 for it, with what its unzip said (11: no such file), not 404. */
static int gone(const uint8_t* b, size_t size)
{
    static const char k[] = "exit status: 11";
    for (size_t i = 0; b && i + sizeof k - 1 <= size; i++) if (!memcmp(b + i, k, sizeof k - 1)) return 1;
    return 0;
}

/* levels/files/<name>: there already, or asked for; only kept if it is what its name says */
static uint8_t* file_of(HINTERNET net, const char* h, size_t* size, int* code)
{
    char path[80], now[41];
    uint8_t sum[20], *b;
    snprintf(path, sizeof path, "levels\\files\\%s", h);
    *code = 200;
    if ((b = load(path, size)) != NULL) {
        if (sha1(b, *size, sum) && (hex(sum, now), !strcmp(now, h))) return b;
        free(b);
    }
    for (int k = 0; net && k < 4; k++) {
        if (k) Sleep(1000u << k);
        b = ask(net, h, size, code);
        if (*code == 503 && gone(b, *size)) *code = 404;
        if (b && *code == 200 && sha1(b, *size, sum) && (hex(sum, now), !strcmp(now, h))) {
            FILE* f = fopen(path, "wb");
            const int ok = f && fwrite(b, 1, *size, f) == *size;
            if (f) fclose(f);
            if (ok) return b;
            DeleteFileA(path);
        }
        free(b);
        if (*code == 404) break;
    }
    return NULL;
}

/* A level's files, from the root on: each names the ones it uses. net NULL: only
 * what is here already. Returns how many, or 0 with the reason in say. */
static int collect(HINTERNET net, const char* root, char (*names)[41], wchar_t* say, int* missing)
{
    int n = 1;
    *missing = 0;
    strcpy(names[0], root);
    for (int i = 0; i < n; i++) {
        size_t size;
        int code;
        if (net) swprintf(say, 160, L"Getting the level: file %d of %d.", i + 1, n);
        uint8_t* b = file_of(net, names[i], &size, &code);
        if (!b) {
            if (i == 0) {
                wcscpy(say, code == 404 ? L"The archive doesn't have this level." : 
                          code ? L"archive.org is too busy right now. Try again in a few minutes." :
                                 L"Couldn't reach archive.org. Check the internet connection.");
                return 0;
            }
            if (code != 404) { wcscpy(say, L"The download stopped. Choose the level again to go on."); return 0; }
            names[i][0] = 0;            /* some were gone from the server already */
            ++*missing;
            continue;
        }
        const int list = size > 16 && (b[3] == 'b' || b[3] == 't') && memcmp(b, "TEX", 3) && memcmp(b, "GTF", 3);
        if (i == 0 && (!list || memcmp(b, "LVL", 3))) { free(b); wcscpy(say, L"This isn't a level the game can open."); return 0; }
        if (list) {
            const uint32_t made = be(b + 4), at = be(b + 8);
            if (made > NEWEST) {
                free(b);
                wcscpy(say, L"This one needs a newer version of the game than your disc has.");
                return 0;
            }
            if (made >= 0x109 && at >= 12 && at + 4 <= size) {
                uint32_t count = be(b + at);
                for (size_t p = at + 4; count && p < size; count--) {
                    const int kind = b[p++];
                    if (kind & 2) p += 4;
                    else if (kind & 1) {
                        char h[41];
                        int known = 0;
                        if (p + 20 > size) break;
                        hex(b + p, h);
                        p += 20;
                        for (int k = 0; k < n && !known; k++) known = !strcmp(names[k], h);
                        if (!known && n < MAX_FILES) strcpy(names[n++], h);
                    }
                    p += 4;
                }
            }
        }
        free(b);
    }
    return n;
}

#ifdef LBP_PS5
static void* getting(void* arg)
#else
static DWORD WINAPI getting(LPVOID arg)
#endif
{
    char* root = (char*)arg;
    char (*names)[41] = malloc(MAX_FILES * sizeof *names);
    int n = 0, missing = 0;
    CreateDirectoryA("levels", NULL);
    CreateDirectoryA("levels\\files", NULL);
#ifdef LBP_PS5
    HINTERNET net = lbp_http_open();
    if (net && names) n = collect(net, root, names, s_say, &missing);
    else wcscpy(s_say, L"The PS5 didn't allow the download.");
    lbp_http_close(net);
#else
    HINTERNET net = WinHttpOpen(L"LevelList/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0);
    if (net && names) {
        WinHttpSetTimeouts(net, 15000, 15000, 30000, 60000);
        n = collect(net, root, names, s_say, &missing);
    } else wcscpy(s_say, L"Windows didn't allow the download.");
    if (net) WinHttpCloseHandle(net);
#endif
    if (n) {
        strcpy(s_ready, root);
        if (missing) swprintf(s_say, 160, L"Ready, though %d of its pictures or objects are lost. A again restarts into it.", missing);
        else wcscpy(s_say, L"Ready. Choose it again to restart, then go to Story, The Gardens, First Steps.");
    }
    free(names);
    free(root);
    InterlockedExchange(&s_state, n ? LBP_LV_READY : LBP_LV_FAILED);
    return 0;
}

void lbp_level_get(const lbp_level* lv)
{
    if (!lv || s_state == LBP_LV_GETTING) return;
    s_ready[0] = 0;
    wcscpy(s_say, L"Asking archive.org for the level.");
    InterlockedExchange(&s_state, LBP_LV_GETTING);
#ifdef LBP_PS5
    pthread_t t;
    if (pthread_create(&t, NULL, getting, _strdup(lv->root)) == 0) pthread_detach(t);
    else InterlockedExchange(&s_state, LBP_LV_FAILED);
#else
    HANDLE t = CreateThread(NULL, 0, getting, _strdup(lv->root), 0, NULL);
    if (t) CloseHandle(t);
    else InterlockedExchange(&s_state, LBP_LV_FAILED);
#endif
}
int lbp_level_state(wchar_t* say, int n) { if (say) { wcsncpy(say, s_say, (size_t)n - 1); say[n - 1] = 0; } return (int)s_state; }
int lbp_level_is_ready(const lbp_level* lv) { return lv && s_state == LBP_LV_READY && !strcmp(s_ready, lv->root); }

/* The launcher starts the game again when this file is there. */
static int s_last_read;
int lbp_level_play(const lbp_level* lv)
{
    CreateDirectoryA("levels", NULL);
    FILE* f = fopen("levels\\next.txt", "wb");
    if (!f) return 0;
    if (lv) {
        fprintf(f, "%s\n%s\n", lv->root, lv->name);
        /* kept after the start that plays it, so the Levels page can show it next time (#10) */
        FILE* last = fopen("levels\\last.txt", "wb");
        if (last) { fprintf(last, "%s\n", lv->root); fclose(last); }
        s_last_read = 0;
    }
    else fputs("story\n", f);
    fclose(f);
    return 1;
}

/* ---- the world a level is played in ------------------------------------- */

#define WORLD "levels\\world"
static wchar_t s_playing[128];
const wchar_t* lbp_level_playing(void) { return s_playing[0] ? s_playing : NULL; }

/* levels\last.txt is read once, and again after a level is chosen (s_last_read, above) */
const char* lbp_level_last(void)
{
    static char root[64];
    if (s_last_read) return root;
    s_last_read = 1;
    root[0] = 0;
    FILE* f = fopen("levels\\last.txt", "rb");
    if (!f) return root;
    if (!fgets(root, sizeof root, f)) root[0] = 0;
    fclose(f);
    root[strcspn(root, "\r\n")] = 0;
    return root;
}

#ifdef LBP_PS5
/* The PS5 ends an app that makes a link, so the runtime asks here where such a file really is */
static char s_world[MAX_PATH], s_hdd[MAX_PATH];
static int is_big(const char* name) { return strstr(name, ".fsb") || strstr(name, ".farc") || strstr(name, ".sdat"); }
static void path_link(char* path, size_t cap)
{
    static const char* const folders[] = { "PS3_GAME/USRDIR/gamedata", "PS3_GAME/TROPDIR", "cache" };
    char to[MAX_PATH], rel[MAX_PATH];
    const size_t w = strlen(s_world);
    if (!w || strncmp(path, s_world, w) || path[w] != '/') return;
    snprintf(rel, sizeof rel, "%s", path + w + 1);
    for (int i = 0; i < 3; i++) {
        const size_t n = strlen(folders[i]);
        if (!strncmp(rel, folders[i], n) && (!rel[n] || rel[n] == '/')) { snprintf(path, cap, "%s/%s", s_hdd, rel); return; }
    }
    if (!strcmp(rel, "game/BCES00141/USRDIR/data.farc")) { snprintf(path, cap, "%s/PS3_GAME/USRDIR/data.farc", s_world); return; }
    if (strncmp(rel, "game/", 5) || !is_big(rel) || access(path, F_OK) == 0) return;
    snprintf(to, sizeof to, "%s/%s", s_hdd, rel);
    if (access(to, F_OK) == 0) snprintf(path, cap, "%s", to);
}
static void junction(const char* link_path, const char* to) { (void)link_path; (void)to; }
#else
static void junction(const char* link, const char* to)
{
    char cmd[2400], full[1024];
    if (there(link) || !GetFullPathNameA(to, sizeof full, full, NULL)) return;
    STARTUPINFOA si = { .cb = sizeof si };
    PROCESS_INFORMATION pi;
    snprintf(cmd, sizeof cmd, "cmd.exe /d /c mklink /J \"%s\" \"%s\"", link, full);
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) return;
    WaitForSingleObject(pi.hProcess, 10000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
}
#endif

/* a folder and what is in it. link: sounds, which nothing writes to, are the same file twice */
static void mirror(const char* from, const char* to, int link)
{
    char a[1024], b[1024];
    WIN32_FIND_DATAA f;
    CreateDirectoryA(to, NULL);
    snprintf(a, sizeof a, "%s\\*", from);
    HANDLE h = FindFirstFileA(a, &f);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!strcmp(f.cFileName, ".") || !strcmp(f.cFileName, "..")) continue;
        if (!_stricmp(f.cFileName, "data.farc") || !_strnicmp(f.cFileName, "EBOOT.", 6)) continue;
        snprintf(a, sizeof a, "%s\\%s", from, f.cFileName);
        snprintf(b, sizeof b, "%s\\%s", to, f.cFileName);
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) mirror(a, b, link);
#ifdef LBP_PS5
        else if (link && is_big(f.cFileName)) continue;     /* path_link finds it */
#else
        else if (link && (strstr(f.cFileName, ".fsb") || strstr(f.cFileName, ".farc") || strstr(f.cFileName, ".sdat"))) { if (!there(b) && !CreateHardLinkA(b, a, NULL)) CopyFileA(a, b, FALSE); }
#endif
        else CopyFileA(a, b, FALSE);
    } while (FindNextFileA(h, &f));
    FindClose(h);
}

typedef struct { uint8_t sha[20]; uint32_t at, size; } farc_entry;
static int by_sha(const void* a, const void* b) { return memcmp(a, b, 20); }

/* the disc's data.farc and blurayguids.map with the level in them */
static int put_level(const char* hdd, const char* root, char (*names)[41], int n)
{
    char path[1024];
    size_t size, msize, rsize = 0;
    int ok = 0;
    snprintf(path, sizeof path, "%s\\PS3_GAME\\USRDIR\\data.farc", hdd);
    uint8_t* farc = load(path, &size);
    snprintf(path, sizeof path, "%s\\PS3_GAME\\USRDIR\\output\\blurayguids.map", hdd);
    uint8_t* map = load(path, &msize);
    farc_entry* e = NULL;
    FILE* f = NULL;
    if (!farc || !map || size < 8 || memcmp(farc + size - 4, "FARC", 4)) goto done;
    const uint32_t had = be(farc + size - 8);
    if ((uint64_t)had * 28 + 8 > size) goto done;
    const size_t table = size - 8 - (size_t)had * 28;
    uint32_t count = had, at = (uint32_t)table;
    e = (farc_entry*)malloc((size_t)(had + (uint32_t)n) * sizeof *e);
    if (!e) goto done;
    for (uint32_t i = 0; i < had; i++) {
        const uint8_t* p = farc + table + i * 28;
        memcpy(e[i].sha, p, 20); e[i].at = be(p + 20); e[i].size = be(p + 24);
    }
    f = fopen(WORLD "\\PS3_GAME\\USRDIR\\data.farc", "wb");
    if (!f || fwrite(farc, 1, table, f) != table) goto done;
    for (int i = 0; i < n; i++) {
        size_t one;
        farc_entry k;
        if (!names[i][0]) continue;
        for (int j = 0; j < 20; j++) { unsigned v; sscanf(names[i] + 2 * j, "%2x", &v); k.sha[j] = (uint8_t)v; }
        snprintf(path, sizeof path, "levels\\files\\%s", names[i]);
        uint8_t* b = load(path, &one);
        if (!b) goto done;
        if (i == 0) rsize = one;
        if (!bsearch(k.sha, e, had, sizeof *e, by_sha)) {
            k.at = at; k.size = (uint32_t)one;
            if (fwrite(b, 1, one, f) != one) { free(b); goto done; }
            at += (uint32_t)one;
            e[count++] = k;
        }
        free(b);
    }
    qsort(e, count, sizeof *e, by_sha);
    for (uint32_t i = 0; i < count; i++) {
        uint8_t p[28];
        memcpy(p, e[i].sha, 20); put_be(p + 20, e[i].at); put_be(p + 24, e[i].size);
        if (fwrite(p, 1, 28, f) != 28) goto done;
    }
    uint8_t tail[8] = { 0, 0, 0, 0, 'F', 'A', 'R', 'C' };
    put_be(tail, count);
    if (fwrite(tail, 1, 8, f) != 8) goto done;

    /* path length, path, date (8), size (4), SHA-1, number */
    uint32_t left = be(map + 4);
    for (size_t p = 8; left && p + 4 <= msize; left--) {
        p += 4 + be(map + p);
        if (p + 36 > msize) goto done;
        if (be(map + p + 32) == FIRST_STEPS) {
            put_be(map + p + 8, (uint32_t)rsize);
            for (int j = 0; j < 20; j++) { unsigned v; sscanf(root + 2 * j, "%2x", &v); map[p + 12 + j] = (uint8_t)v; }
            ok = 1;
        }
        p += 36;
    }
    if (ok) {
        FILE* m = fopen(WORLD "\\PS3_GAME\\USRDIR\\output\\blurayguids.map", "wb");
        ok = m && fwrite(map, 1, msize, m) == msize;
        if (m) fclose(m);
    }
done:
    if (f && fclose(f)) ok = 0;
    free(farc); free(map); free(e);
    return ok;
}

void lbp_level_at_start(void)
{
    char root[64] = "", name[256] = "", from[1024], full[1024];
    wchar_t say[160];
    int missing;
    FILE* f = fopen("levels\\next.txt", "rb");
#ifdef LBP_PS5
    extern void lbp_ps5_log(const char* line);   /* stderr isn't a file yet this early */
    if (!f) { char no[200]; snprintf(no, sizeof no, "levels: no next.txt (%s): the story", strerror(errno)); lbp_ps5_log(no); }
#endif
    if (!f) return;
    if (fgets(root, sizeof root, f) && fgets(name, sizeof name, f)) name[strcspn(name, "\r\n")] = 0;
    fclose(f);
    DeleteFileA("levels\\next.txt");
    root[strcspn(root, "\r\n")] = 0;
    if (strlen(root) != 40 || strspn(root, "0123456789abcdef") != 40) return;     /* the story */
    char hdd[800];              /* not getenv: boot_main.cpp's would remember this answer */
    const DWORD got = GetEnvironmentVariableA("PS3_VFS_ROOT", hdd, sizeof hdd);
    if (!got || got >= sizeof hdd) strcpy(hdd, "hdd");
    char (*names)[41] = malloc(MAX_FILES * sizeof *names);
    const int n = names ? collect(NULL, root, names, say, &missing) : 0;
    if (n) {
        CreateDirectoryA(WORLD, NULL);
        CreateDirectoryA(WORLD "\\PS3_GAME", NULL);
        CreateDirectoryA(WORLD "\\PS3_GAME\\USRDIR", NULL);
        snprintf(from, sizeof from, "%s\\PS3_GAME\\USRDIR\\gamedata", hdd);
        junction(WORLD "\\PS3_GAME\\USRDIR\\gamedata", from);
        snprintf(from, sizeof from, "%s\\PS3_GAME\\TROPDIR", hdd);
        junction(WORLD "\\PS3_GAME\\TROPDIR", from);
        snprintf(from, sizeof from, "%s\\cache", hdd);     /* everything in it goes by its SHA-1 */
        junction(WORLD "\\cache", from);
        /* not the folders above: FindFirstFile would walk into the disc's gamedata */
        static const char* const loose[] = { "PARAM.SFO", "ICON0.PNG", "PS3LOGO.DAT", "USRDIR\\data.sdat", "USRDIR\\data.sdat.dec" };
        for (int i = 0; i < 5; i++) {
            char to[1024];
            snprintf(from, sizeof from, "%s\\PS3_GAME\\%s", hdd, loose[i]);
            snprintf(to, sizeof to, WORLD "\\PS3_GAME\\%s", loose[i]);
            CopyFileA(from, to, FALSE);
        }
        CreateDirectoryA(WORLD "\\PS3_GAME\\USRDIR\\output", NULL);
        snprintf(from, sizeof from, "%s\\home", hdd);
        mirror(from, WORLD "\\home", 0);
        snprintf(from, sizeof from, "%s\\game", hdd);
        mirror(from, WORLD "\\game", 1);
        if (put_level(hdd, root, names, n)) {
            const char* installed = WORLD "\\game\\BCES00141\\USRDIR\\data.farc";
#ifdef LBP_PS5
            installed = WORLD "\\PS3_GAME\\USRDIR\\data.farc";
            lbp_slashes(s_hdd, sizeof s_hdd, hdd);
            GetFullPathNameA(WORLD, sizeof s_world, s_world, NULL);
            g_ps3_host_options.path_link = path_link;
#else
            DeleteFileA(installed);
            if (!CreateHardLinkA(installed, WORLD "\\PS3_GAME\\USRDIR\\data.farc", NULL))
                CopyFileA(WORLD "\\PS3_GAME\\USRDIR\\data.farc", installed, FALSE);
#endif
            if (there(installed) && GetFullPathNameA(WORLD, sizeof full, full, NULL)) {
                _putenv_s("PS3_VFS_ROOT", full);
#ifdef LBP_V130
                _putenv_s("PS3_HDD0_ROOT", full);   /* the update's files are read from /dev_hdd0 */
#endif
                MultiByteToWideChar(CP_UTF8, 0, name[0] ? name : "Community level", -1, s_playing, 128);
                s_playing[127] = 0;
            }
        }
    }
#ifdef LBP_PS5
    char was[200];
    snprintf(was, sizeof was, "levels: %s: %d files, %s", root, n, s_playing[0] ? "in place of First Steps" : "not possible, the story instead");
    lbp_ps5_log(was);
#endif
    fprintf(stderr, "[levels] %s: %d files, %s\n", root, n, s_playing[0] ? "in place of First Steps" : "not possible, the story instead");
    free(names);
}
#endif
