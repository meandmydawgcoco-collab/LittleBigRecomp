/* Trophies for the menu: names and descriptions come from the game's own
 * TROPHY.TRP (its TROP.SFM is plain XML), which were won from the file the
 * runtime's sceNpTrophy keeps (gamedata/trophies/NPWR00160.json). A trophy won
 * while playing is shown for a few seconds in the corner. */
#include "trophies.h"
#include "settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#define MOST 128
static lbp_trophy s_all[MOST];
static int s_count, s_named;
static unsigned char s_won[MOST], s_seen[MOST];
static int s_polled;
static wchar_t s_toast[160];
static unsigned long long s_toast_until;

static unsigned long long ms_now(void)
{
#ifdef _WIN32
    return GetTickCount64();
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (unsigned long long)t.tv_sec * 1000ull + (unsigned long long)t.tv_nsec / 1000000ull;
#endif
}

static void utf8_to_wide(const char* s, int n, wchar_t* out, int cap)
{
#ifdef _WIN32
    int k = MultiByteToWideChar(CP_UTF8, 0, s, n, out, cap - 1);
    out[k > 0 ? k : 0] = 0;
#else
    /* UTF-8 */
    int k = 0;
    for (int i = 0; i < n && s[i] && k < cap - 1; ) {
        const unsigned char c = (unsigned char)s[i];
        const int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        unsigned v = more == 3 ? c & 7u : more == 2 ? c & 15u : more == 1 ? c & 31u : c;
        i++;
        for (int j = 0; j < more && i < n; j++, i++) v = v << 6 | ((unsigned char)s[i] & 63u);
        out[k++] = (wchar_t)v;
    }
    out[k] = 0;
#endif
}

/* the text between <tag> and </tag> after `from`, with &amp; and friends put back */
static const char* inner(const char* from, const char* end, const char* tag, wchar_t* out, int cap)
{
    char open[24], close[24];
    snprintf(open, sizeof open, "<%s>", tag);
    snprintf(close, sizeof close, "</%s>", tag);
    const char* a = strstr(from, open);
    if (!a || a > end) { out[0] = 0; return from; }
    a += strlen(open);
    const char* b = strstr(a, close);
    if (!b || b > end) { out[0] = 0; return from; }
    char tmp[512];
    int n = 0;
    for (const char* p = a; p < b && n < (int)sizeof tmp - 1; p++) {
        if (*p == '&') {
            if (!strncmp(p, "&amp;", 5)) { tmp[n++] = '&'; p += 4; continue; }
            if (!strncmp(p, "&apos;", 6)) { tmp[n++] = '\''; p += 5; continue; }
            if (!strncmp(p, "&quot;", 6)) { tmp[n++] = '"'; p += 5; continue; }
            if (!strncmp(p, "&lt;", 4)) { tmp[n++] = '<'; p += 3; continue; }
            if (!strncmp(p, "&gt;", 4)) { tmp[n++] = '>'; p += 3; continue; }
        }
        tmp[n++] = *p;
    }
    utf8_to_wide(tmp, n, out, cap);
    return b;
}

static int read_names(const char* trp)
{
    FILE* f = fopen(trp, "rb");
    if (!f) return 0;
    unsigned char h[0x40];
    int ok = 0;
    if (fread(h, 1, sizeof h, f) == sizeof h && h[0] == 0xDC && h[1] == 0xA2) {
        const uint32_t n = (uint32_t)h[16] << 24 | h[17] << 16 | h[18] << 8 | h[19];
        const uint32_t size = (uint32_t)h[20] << 24 | h[21] << 16 | h[22] << 8 | h[23];
        for (uint32_t i = 0; i < n && i < 200 && !ok; i++) {
            unsigned char e[64];
            if (size < 48 || size > 64 || fseek(f, 0x40 + (long)(i * size), SEEK_SET) || fread(e, 1, size, f) != size) break;
            if (strncmp((const char*)e, "TROP.SFM", 32)) continue;
            uint64_t off = 0, len = 0;
            for (int k = 0; k < 8; k++) { off = off << 8 | e[32 + k]; len = len << 8 | e[40 + k]; }
            if (len > (1u << 20)) break;
            char* x = (char*)malloc((size_t)len + 1);
            if (x && !fseek(f, (long)off, SEEK_SET) && fread(x, 1, (size_t)len, f) == len) {
                x[len] = 0;
                const char* end = x + len;
                for (const char* p = strstr(x, "<trophy "); p && s_count < MOST; p = strstr(p + 1, "<trophy ")) {
                    const char* stop = strstr(p, "</trophy>");
                    if (!stop) break;
                    lbp_trophy* t = &s_all[s_count];
                    const char* id = strstr(p, "id=\"");
                    const char* ty = strstr(p, "ttype=\"");
                    t->id = id && id < stop ? atoi(id + 4) : s_count;
                    t->grade = ty && ty < stop ? ty[7] : 'B';
                    const char* at = inner(p, stop, "name", t->name, 64);
                    inner(at, stop, "detail", t->detail, 160);
                    s_count++;
                }
                (void)end;
                ok = s_count > 0;
            }
            free(x);
        }
    }
    fclose(f);
    return ok;
}

static void find_names(void)
{
    static const char* const roots[] = { "PS3_HDD0_ROOT", "PS3_VFS_ROOT" };
    static const char* const at[] = { "game/BCES00141/TROPDIR/NPWR00160_00/TROPHY.TRP",
                                      "PS3_GAME/TROPDIR/NPWR00160_00/TROPHY.TRP" };
    char p[1024];
    for (int r = 0; r < 2; r++) {
        const char* root = getenv(roots[r]);
        if (!root || !*root) continue;
        for (int i = 0; i < 2; i++) {
            snprintf(p, sizeof p, "%s/%s", root, at[i]);
            if (read_names(p)) return;
        }
    }
    for (int i = 0; i < 2; i++)
        if (read_names(at[i])) return;
}

static void read_won(unsigned char* won)
{
    char p[1024];
    const char* root = getenv("PS3_TROPHY_ROOT");   /* the PS5: see sceNpTrophy.c */
    if (!root || !*root) root = getenv("PS3_GAMEDATA_ROOT");
    snprintf(p, sizeof p, "%s/trophies/NPWR00160.json", root && *root ? root : "gamedata");
    memset(won, 0, MOST);
    FILE* f = fopen(p, "rb");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        const char* id = strstr(line, "\"id\":");
        if (!id) continue;
        const int n = atoi(id + 5);
        if (n >= 0 && n < MOST) won[n] = 1;
    }
    fclose(f);
}

void lbp_trophies_poll(void)
{
    if (!s_named) { s_named = 1; find_names(); }
    unsigned char now[MOST];
    read_won(now);
    for (int i = 0; i < MOST; i++) {
        if (now[i] && !s_seen[i] && s_polled && lbp_setting(LBP_TROPHY_POPUP)) {
            const lbp_trophy* t = NULL;
            for (int k = 0; k < s_count; k++) if (s_all[k].id == i) t = &s_all[k];
            swprintf(s_toast, 160, L"\x2605 Trophy: %ls", t && t->name[0] ? t->name : L"a new one");
            s_toast_until = ms_now() + 6000;
        }
        s_seen[i] = now[i];
    }
    memcpy(s_won, now, MOST);
    s_polled = 1;
}

int lbp_trophy_count(void) { return s_count; }
const lbp_trophy* lbp_trophy_at(int i) { return i >= 0 && i < s_count ? &s_all[i] : NULL; }
int lbp_trophy_won(int id) { return id >= 0 && id < MOST && s_won[id]; }
int lbp_trophies_won(void)
{
    int n = 0;
    for (int i = 0; i < s_count; i++) n += lbp_trophy_won(s_all[i].id);
    return n;
}
const wchar_t* lbp_trophy_toast(void) { return ms_now() < s_toast_until ? s_toast : NULL; }
