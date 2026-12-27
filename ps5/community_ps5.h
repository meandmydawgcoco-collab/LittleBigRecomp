/* What src/port/community.c needs from Windows, on the PS5: files and folders (Windows paths, with
 * backslashes, are turned into the PS5's), SHA-1, and fetching from archive.org with the PS5's own HTTPS
 * (libSceHttp, which checks the server's certificate as every PS5 app does). */
#ifndef LBP_COMMUNITY_PS5_H
#define LBP_COMMUNITY_PS5_H
#include "menu_ps5.h"
#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <stdarg.h>
#include <unistd.h>

static void lbp_logf(const char* fmt, ...)
{
    char line[512];
    va_list a;
    va_start(a, fmt);
    vsnprintf(line, sizeof line, fmt, a);
    va_end(a);
    lbp_ps5_log(line);
}

#define MAX_PATH 1024
#define FALSE 0
#define TRUE 1
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFFu
#define FILE_ATTRIBUTE_DIRECTORY 0x10u
#define INVALID_HANDLE_VALUE ((HANDLE)NULL)
typedef void* HANDLE;
typedef struct { DWORD dwFileAttributes; char cFileName[256]; } WIN32_FIND_DATAA;

static void lbp_slashes(char* out, size_t n, const char* path)
{
    /* the PS5 lets no app change its folder, so a path without one is made a full one here */
    snprintf(out, n, "%s%s", path[0] == '/' || path[0] == '\\' ? "" : "/app0/", path);
    for (char* p = out; *p; p++) if (*p == '\\') *p = '/';
}

static FILE* lbp_fopen(const char* path, const char* mode)
{
    char p[MAX_PATH];
    lbp_slashes(p, sizeof p, path);
    return fopen(p, mode);
}
#define fopen lbp_fopen

static DWORD GetFileAttributesA(const char* path)
{
    char p[MAX_PATH];
    struct stat st;
    lbp_slashes(p, sizeof p, path);
    if (stat(p, &st) != 0) return INVALID_FILE_ATTRIBUTES;
    return S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : 0x80u;
}
static int CreateDirectoryA(const char* path, void* unused)
{
    char p[MAX_PATH];
    (void)unused;
    lbp_slashes(p, sizeof p, path);
    return mkdir(p, 0777) == 0;
}
static int DeleteFileA(const char* path)
{
    char p[MAX_PATH];
    lbp_slashes(p, sizeof p, path);
    return unlink(p) == 0;
}
static int CopyFileA(const char* from, const char* to, int fail_if_there)
{
    char a[MAX_PATH], b[MAX_PATH];
    static char buf[1 << 16];
    lbp_slashes(a, sizeof a, from);
    lbp_slashes(b, sizeof b, to);
    if (fail_if_there && access(b, F_OK) == 0) return 0;
    FILE* x = fopen(a, "rb");
    FILE* y = x ? fopen(b, "wb") : NULL;
    int ok = x && y;
    size_t n;
    while (ok && (n = fread(buf, 1, sizeof buf, x)) > 0) ok = fwrite(buf, 1, n, y) == n;
    if (x) fclose(x);
    if (y && fclose(y)) ok = 0;
    return ok;
}
static DWORD GetFullPathNameA(const char* rel, DWORD n, char* out, char** unused)
{
    char cwd[MAX_PATH], p[MAX_PATH];
    (void)unused;
    lbp_slashes(p, sizeof p, rel);
    if (p[0] == '/') snprintf(out, n, "%s", p);
    else if (getcwd(cwd, sizeof cwd)) snprintf(out, n, "%s/%s", cwd, p);
    else return 0;
    return (DWORD)strlen(out);
}
static DWORD GetEnvironmentVariableA(const char* name, char* out, DWORD n)
{
    const char* v = getenv(name);
    if (!v) return 0;
    const size_t len = strlen(v);
    if (len >= n) return (DWORD)len + 1;
    memcpy(out, v, len + 1);
    return (DWORD)len;
}
static int _putenv_s(const char* name, const char* value) { return setenv(name, value, 1); }
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
#define _strdup strdup
static void Sleep(DWORD ms) { usleep((useconds_t)ms * 1000u); }

/* "dir\*" or "dir\prefix*": the names in dir starting with prefix */
typedef struct { DIR* d; char dir[MAX_PATH]; char prefix[256]; } lbp_find;
static int FindNextFileA(HANDLE h, WIN32_FIND_DATAA* f)
{
    lbp_find* s = (lbp_find*)h;
    struct dirent* e;
    while ((e = readdir(s->d)) != NULL) {
        if (strncmp(e->d_name, s->prefix, strlen(s->prefix))) continue;
        char p[MAX_PATH * 2];
        struct stat st;
        snprintf(p, sizeof p, "%s/%s", s->dir, e->d_name);
        f->dwFileAttributes = stat(p, &st) == 0 && S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : 0x80u;
        snprintf(f->cFileName, sizeof f->cFileName, "%s", e->d_name);
        return 1;
    }
    return 0;
}
static HANDLE FindFirstFileA(const char* pattern, WIN32_FIND_DATAA* f)
{
    lbp_find* s = (lbp_find*)calloc(1, sizeof *s);
    if (!s) return INVALID_HANDLE_VALUE;
    lbp_slashes(s->dir, sizeof s->dir, pattern);
    char* slash = strrchr(s->dir, '/');
    const char* name = slash ? slash + 1 : s->dir;
    snprintf(s->prefix, sizeof s->prefix, "%s", name);
    char* star = strchr(s->prefix, '*');
    if (star) *star = 0;
    if (slash) *slash = 0; else strcpy(s->dir, ".");
    s->d = opendir(s->dir);
    if (!s->d || !FindNextFileA(s, f)) { if (s->d) closedir(s->d); free(s); return INVALID_HANDLE_VALUE; }
    return s;
}
static void FindClose(HANDLE h) { lbp_find* s = (lbp_find*)h; if (s) { closedir(s->d); free(s); } }

/* ---- SHA-1 ---- */
static int lbp_sha1(const uint8_t* b, size_t n, uint8_t out[20])
{
    uint32_t h[5] = { 0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u };
    const uint64_t bits = (uint64_t)n * 8;
    const size_t total = ((n + 8) / 64 + 1) * 64;
    for (size_t at = 0; at < total; at += 64) {
        uint8_t blk[64];
        uint32_t w[80];
        for (int i = 0; i < 64; i++) {
            const size_t k = at + (size_t)i;
            blk[i] = k < n ? b[k] : k == n ? 0x80 : 0;
        }
        if (at + 64 == total) for (int i = 0; i < 8; i++) blk[56 + i] = (uint8_t)(bits >> (56 - 8 * i));
        for (int i = 0; i < 16; i++) w[i] = (uint32_t)blk[4 * i] << 24 | (uint32_t)blk[4 * i + 1] << 16 | (uint32_t)blk[4 * i + 2] << 8 | blk[4 * i + 3];
        for (int i = 16; i < 80; i++) { const uint32_t x = w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16]; w[i] = x << 1 | x >> 31; }
        uint32_t a = h[0], c1 = h[1], c2 = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; i++) {
            uint32_t f, k;
            if (i < 20) { f = (c1 & c2) | (~c1 & d); k = 0x5A827999u; }
            else if (i < 40) { f = c1 ^ c2 ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (c1 & c2) | (c1 & d) | (c2 & d); k = 0x8F1BBCDCu; }
            else { f = c1 ^ c2 ^ d; k = 0xCA62C1D6u; }
            const uint32_t t = (a << 5 | a >> 27) + f + e + k + w[i];
            e = d; d = c2; c2 = c1 << 30 | c1 >> 2; c1 = a; a = t;
        }
        h[0] += a; h[1] += c1; h[2] += c2; h[3] += d; h[4] += e;
    }
    for (int i = 0; i < 20; i++) out[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
    return 1;
}

/* ---- HTTPS, with the PS5's libSceHttp ---- */
int sceNetInit(void);
int sceNetPoolCreate(const char* name, int size, int flags);
int sceSslInit(size_t pool);
int sceHttpInit(int net_pool, int ssl_ctx, size_t pool);
int sceHttpCreateTemplate(int http_ctx, const char* agent, int version, int auto_proxy);
int sceHttpDeleteTemplate(int id);
int sceHttpCreateConnectionWithURL(int tmpl, const char* url, int keep_alive);
int sceHttpDeleteConnection(int id);
int sceHttpCreateRequestWithURL(int conn, int method, const char* url, uint64_t length);
int sceHttpDeleteRequest(int id);
int sceHttpSetAutoRedirect(int id, int on);
int sceHttpSetConnectTimeOut(int id, uint32_t usec);
int sceHttpSetRecvTimeOut(int id, uint32_t usec);
int sceHttpSendRequest(int req, const void* data, size_t size);
int sceHttpGetStatusCode(int req, int* code);
int sceHttpReadData(int req, void* data, size_t size);

typedef struct lbp_http_template* HINTERNET;      /* the template's number, or NULL */
/* Its pools come out of the small part of memory the PS5's own libraries and every thread's stack share: once the game
 * runs there can be too little left (sceSslInit says 0x8002000C), so the menu's thread asks for them as the app starts. */
static int lbp_http_pools(void)
{
    static int ctx = -1;
    if (ctx < 0) {
        sceNetInit();
        const int net = sceNetPoolCreate("lbp-levels", 64 * 1024, 0);
        const int ssl = sceSslInit(512 * 1024);
        ctx = net >= 0 && ssl >= 0 ? sceHttpInit(net, ssl, 256 * 1024) : -1;
        if (ctx < 0) { lbp_logf("levels: the PS5's HTTPS couldn't start (net %d, ssl %d, http %d)", net, ssl, ctx); ctx = -1; }
    }
    return ctx;
}
void lbp_http_early(void) { (void)lbp_http_pools(); }
static HINTERNET lbp_http_open(void)
{
    const int ctx = lbp_http_pools();
    if (ctx < 0) return NULL;
    const int t = sceHttpCreateTemplate(ctx, "LevelList/1.0", 2, 1);
    if (t <= 0) { lbp_logf("levels: no HTTP template (%d)", t); return NULL; }
    sceHttpSetAutoRedirect(t, 1);
    sceHttpSetConnectTimeOut(t, 15u * 1000000u);
    sceHttpSetRecvTimeOut(t, 60u * 1000000u);
    return (HINTERNET)(intptr_t)t;
}
static void lbp_http_close(HINTERNET t) { if (t) sceHttpDeleteTemplate((int)(intptr_t)t); }

/* url's body (up to 64 MB) and its HTTP status in *code */
static uint8_t* lbp_http_get(HINTERNET tmpl, const char* url, size_t* size, int* code)
{
    const int t = (int)(intptr_t)tmpl;
    uint8_t* b = NULL;
    size_t room = 0;
    *size = 0; *code = 0;
    const int c = sceHttpCreateConnectionWithURL(t, url, 1);
    const int r = c > 0 ? sceHttpCreateRequestWithURL(c, 0, url, 0) : -1;
    if (r > 0 && sceHttpSendRequest(r, NULL, 0) >= 0 && sceHttpGetStatusCode(r, code) >= 0 && (*code == 200 || *code == 503))
        for (;;) {
            if (room - *size < 65536) {
                uint8_t* more = room < (64u << 20) ? (uint8_t*)realloc(b, room = room * 2 + 262144) : NULL;
                if (!more) { free(b); b = NULL; break; }
                b = more;
            }
            const int got = sceHttpReadData(r, b + *size, 65536);
            if (got < 0) { free(b); b = NULL; break; }
            if (!got) break;
            *size += (size_t)got;
        }
    else if (r <= 0 || !*code) lbp_logf("levels: %s didn't answer (connection %d, request %d)", url, c, r);
    if (r > 0) sceHttpDeleteRequest(r);
    if (c > 0) sceHttpDeleteConnection(c);
    return b;
}
#endif
