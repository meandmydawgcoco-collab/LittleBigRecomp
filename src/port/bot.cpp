/* A test player (LBP_BOT=<route file>, tests only): plays a level with the buttons a person has, no cheats. The route is
 * read a line at a time; new lines may be added while it runs, so one can be written while watching the game.
 *   to <x> [run|walk] [grab] [hop] [by <frames>]   go left or right until past x; jumps when something is in the way
 *   swing <x> [by <frames>]                        hang on (R1), swing with the motion and let go past x
 *   need <x|y|row> <lt|gt|eq> <v> [back <n>]       check; if not so: again from n lines above (6 times), else stop the route
 *   jump <frames> [left|right|up|down] [grab]      hold X that long
 *   hold <mask> <frames> [left|right|in|out]       hold buttons (R1 0x0800 grabs)
 *   at <x> [jump <n>] [row <r>] [by <frames>]       go to a spot and stand still on it, steering in the air (jump: leap there)
 *   row <0|1|2>        change layer: 0 the front, 2 the back ("to 500 row 2" keeps to one on the way)
 *   in | out           one layer away or nearer
 *   wait <frames>      until <x|y> <lt|gt> <value> [frames]
 *   cp                 a checkpoint: after dying go on from the last one passed
 *   things <x0> <x1> <y0> <y1>                     write down what is in that box
 *   seen <x0> <x1> <y0> <y1> back <n>             go on if a thing is in that box now, else again from n lines above
 *   clear <x0> <x1> <y0> <y1> [frames]              wait until a thing in that box has just moved out of it
 *   say <words>        a line in the log (the driver takes a picture there) */
#include "ppu_recomp.h"
#include "hooks.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>

extern "C" {
extern volatile unsigned ps3_test_pad_buttons; extern volatile int ps3_test_pad_on; extern volatile unsigned char ps3_test_pad_lx, ps3_test_pad_ly;   /* cellPad.c */
double lbp_now_ms(void);
}
/* the player's own small log next to its route: <route>.log */
static const char* path(void);
static void note(const char* f, ...) {
    char b[400]; va_list a; va_start(a, f); vsnprintf(b, sizeof b, f, a); va_end(a); fputs(b, stderr);
    static FILE* o; if (!o && path()) { char p[512]; snprintf(p, sizeof p, "%s.log", path()); o = fopen(p, "w"); } if (o) { fputs(b, o); fflush(o); }
}
static const char* path(void) { static int asked; static const char* p; if (!asked) { asked = 1; p = getenv("LBP_BOT"); if (p && !*p) p = nullptr; } return p; }
static uint32_t s_body, s_thing; static double s_body_at; static uint32_t s_state;

static int s_warp; static float s_wx, s_wy;
extern "C" void lbp_bot_seen(uint32_t body, uint32_t state, uint32_t thing) { if (path()) {
    if (s_warp) {   /* fly there by speed: 1.30 undoes a place that is set */
        const float dx = s_wx - lbp_guest_float(body + 0x30), dy = s_wy - lbp_guest_float(body + 0x34), m = fabsf(dx) > 1500.0f ? 100.0f : 50.0f;
        lbp_set_guest_float(body + 0x20, fmaxf(-m, fminf(m, dx * 0.5f))); lbp_set_guest_float(body + 0x24, fmaxf(-m, fminf(m, dy * 0.5f)));
        if (fabsf(dx) < 40.0f && fabsf(dy) < 40.0f) s_warp = 3;
    }
    s_thing = thing; s_body = body; s_state = state; s_body_at = lbp_now_ms(); } }

/* The things of the level, so moving machines can be timed by eye like a person does. The world keeps them in one
 * array; it is found by following the pointers in Sackboy's own thing to an array that holds him. */
static uint32_t s_list, s_count;
/* sys_memory.h, which cannot be included next to the recompiled code */
#define SYS_MEMORY_ALLOC_MAX 1024
extern "C" {
typedef struct sys_mem_alloc_info {
    int      active;
    uint32_t addr;
    uint32_t size;
    int32_t  container_id;  /* 0 = main pool */
    uint32_t page_size;     /* 0x100000 (1M) or 0x10000 (64K) from the alloc flags */
} sys_mem_alloc_info;
extern sys_mem_alloc_info g_sys_mem_allocs[SYS_MEMORY_ALLOC_MAX];
}
static bool ok(uint32_t p)   /* a pointer to memory the game has */
{
    if ((p & 3) || p < 0x00010000u || p >= 0x20000000u) return false;
    if (p < 0x0FFF0000u) return true;
    for (int i = 0; i < SYS_MEMORY_ALLOC_MAX; i++) { const sys_mem_alloc_info& a = g_sys_mem_allocs[i]; if (a.active && p >= a.addr && p < a.addr + a.size - 0x800u) return true; }
    return false;
}
static bool holds(uint32_t a, uint32_t n) { for (uint32_t i = 0; i < n; i++) if (vm_read32(a + 4 * i) == s_thing) return true; return false; }
static bool find_list(void)
{
    static uint32_t of; static double when;
    if (of == s_thing && s_list) return true;
    if (of == s_thing && lbp_now_ms() - when < 3000.0) return false;
    of = s_thing; when = lbp_now_ms(); s_list = 0;
    note("[bot] thing %08X\n", s_thing);
    if (!ok(s_thing)) return false;
    for (uint32_t t = 0; t < 0x100; t += 4) { const uint32_t w = vm_read32(s_thing + t); if (!ok(w) || w == s_thing) continue;
        for (uint32_t o = 0; o < 0x400; o += 4) { const uint32_t a = vm_read32(w + o), n = vm_read32(w + o + 4);
            if (ok(a) && n >= 8 && n < 30000 && ok(a + 4 * n) && holds(a, n)) { note("[bot] things: %u at %08X (thing+%X -> +%X)\n", n, a, t, o); if (n > s_count || !s_list) { s_list = w + o; s_count = n; } } } }
    if (!s_list) { note("[bot] no list of things for %08X\n", s_thing); for (uint32_t t = 0; t < 0x60; t += 16) note("[bot]  +%02X %08X %08X %08X %08X\n", t, vm_read32(s_thing + t), vm_read32(s_thing + t + 4), vm_read32(s_thing + t + 8), vm_read32(s_thing + t + 12)); }
    return s_list != 0;
}
/* how many things stand in this box; say = write each one down */
static float s_topx, s_topy, s_topmax = 1e9f;   /* the highest thing in the last box looked at, below s_topmax */
static int in_box(float x0, float x1, float y0, float y1, bool say)
{
    if (!find_list()) return -1;
    const uint32_t a = vm_read32(s_list), n = vm_read32(s_list + 4); int hits = 0; s_topy = -1e9f;
    if (!ok(a) || n > 30000) { s_list = 0; return -1; }
    for (uint32_t i = 0; i < n; i++) { const uint32_t t = vm_read32(a + 4 * i); if (!ok(t) || t == s_thing) continue;
        if (!say && !vm_read32(t + 0xC)) continue;   /* an effect without a body */
        const uint32_t f = vm_read32(t + 0x1C); if (!ok(f)) continue;
        const float x = lbp_guest_float(f + 0x40), y = lbp_guest_float(f + 0x44);
        if (!(x >= x0 && x <= x1 && y >= y0 && y <= y1)) continue;
        hits++; if (y > s_topy && y < s_topmax) { s_topx = x; s_topy = y; }
        if (say && hits < 60) note("[bot]   thing %u: %.0f %.0f %.0f parts %d%d%d\n", i, x, y, lbp_guest_float(f + 0x48), vm_read32(t + 0xC) != 0, vm_read32(t + 0x20) != 0, vm_read32(t + 0x28) != 0); }
    return hits;
}

static char s_line[600][96]; static bool s_new; static int s_lines, s_at, s_cp = 0;
/* "cp <x> [y]": the step to go on with after a death, for the checkpoint near that place; plain "cp": the last one reached */
static int cp_at(float x, float y) { float best = 700.0f; int at = s_cp; for (int i = 0; i < s_lines; i++) { float v, h = y; if (sscanf(s_line[i], "cp %f %f", &v, &h) >= 1 && fabsf(v - x) + fabsf(h - y) <= best) { best = fabsf(v - x) + fabsf(h - y); at = i; } }
    fprintf(stderr, "[bot] back at %.0f: step %d\n", x, at); return at; }
static void load(void)
{
    FILE* f = fopen(path(), "rb");
    if (!f) return;
    int n = 0; char b[96], was[96]; strcpy(was, s_line[0]);
    while (n < 600 && fgets(b, sizeof b, f)) { b[strcspn(b, "\r\n")] = 0; if (b[0] && b[0] != '#') strcpy(s_line[n++], b); }
    fclose(f);
    if (n < s_lines || (was[0] && strcmp(was, s_line[0]))) { s_at = 0; s_cp = 0; s_new = true; }   /* a new route */
    s_lines = n;
}
static bool has(const char* l, const char* w) { const char* p = strstr(l, w); return p && p > l && p[-1] == ' ' && (!p[strlen(w)] || p[strlen(w)] == ' '); }

extern "C" void lbp_bot_frame(void)
{
    if (!path()) return;
    static double last; const double now = lbp_now_ms();
    if (now - last < 20.0) return;
    last = now;
    static int frame, in_step, jump_left, quiet, was_still, tries, dead, detour, detour_len, to_row; static float px, py, from_x, best;
    frame++;
    if (frame % 10 == 0) load();
    if (s_new) { s_new = false; in_step = jump_left = 0; }
    if (s_at >= s_lines && !s_lines) { ps3_test_pad_on = 0; return; }
    unsigned b = 0; int lx = 128, ly = 128;
    if (!s_body) return;
    /* nobody walks: a film, a speech bubble (O closes it), or Sackboy standing still, who then needs the stick to wake up */
    if (now - s_body_at > 400.0) quiet++; else quiet = 0;
    if (quiet % 90 == 60) note("[bot] waiting for the game (%d)\n", quiet);
    if (quiet > 60 && quiet % 45 > 38 && (s_at >= s_lines || (strncmp(s_line[s_at], "hold", 4) && strncmp(s_line[s_at], "fly", 3)))) b = 0x2000u;   /* not while flying: O takes the jetpack off */
    const uint32_t form = s_thing ? vm_read32(s_thing + 0x1C) : 0;
    const float z = form ? lbp_guest_float(form + 0x48) : 0.0f; const int row = z > -100.0f ? 0 : z > -300.0f ? 1 : 2;
    const float x = lbp_guest_float(s_body + 0x30), y = lbp_guest_float(s_body + 0x34);
    const bool leapt = fabsf(x - px) + fabsf(y - py) > 1500.0f;
    static float dead_x, dead_y;
    if (s_state >= 3) { if (!dead) note("[bot] DIED at %.0f %.0f in step %d \"%s\"\n", x, y, s_at, s_at < s_lines ? s_line[s_at] : ""); dead = 1; dead_x = x; dead_y = y; }
    if (leapt && frame > 5) note("[bot] moved from %.0f %.0f to %.0f %.0f\n", px, py, x, y);
    /* a death that never shows as a state: his body jumps to 0 0 and later turns up at the checkpoint */
    static int gone; if (leapt && frame > 5 && !dead && s_warp == 0) { if (!gone) note("[bot] LOST from %.0f %.0f in step %d \"%s\"\n", px, py, s_at, s_at < s_lines ? s_line[s_at] : ""); gone = 1; }
    if (gone) { px = x; py = y; ps3_test_pad_buttons = 0; ps3_test_pad_lx = ps3_test_pad_ly = 128; ps3_test_pad_on = 1; if (++gone > 60 && quiet) ps3_test_pad_lx = gone % 40 < 6 ? 200 : gone % 40 > 19 && gone % 40 < 26 ? 56 : 128;   /* a nudge: only then does the game tell where he is */
        if (gone > 60 && !quiet && fabsf(x) + fabsf(y) > 150 && fabsf(x) < 1e6f) { gone = 0; s_at = cp_at(x, y); in_step = jump_left = 0; } return; }
    if (dead && s_state == 0) { dead = 0; if (fabsf(x - dead_x) + fabsf(y - dead_y) > 600.0f) { s_at = cp_at(x, y); in_step = 0; jump_left = 0; } else note("[bot] only singed\n"); }
    if (frame % 15 == 0) note("[bot] step %d/%d \"%s\" at %.0f %.0f row %d state %u\n", s_at, s_lines, s_at < s_lines ? s_line[s_at] : "", x, y, row, s_state);
    const float vx = x - px, vy = y - py, moved = fabsf(vx); px = x; py = y;
    bool done = false;
    if (s_at < s_lines && !dead) {
        const char* l = s_line[s_at]; float v = 0, v2 = 0; int n = 0; if (strncmp(l, "warp", 4)) s_warp = 0; unsigned m = 0; char w[8] = "", o[8] = "";
        if (!in_step) { from_x = best = x; was_still = tries = detour = 0; jump_left = 0; note("[bot] > %s\n", l); }
        in_step++;
        if (has(l, "grab")) b |= 0x0800;
        if (has(l, "left")) lx = 0;
        if (has(l, "right")) lx = 255;
        int want = -1; { const char* p = strstr(l, "row "); if (p) want = atoi(p + 4); }
        const bool pulse = in_step % 14 < 6;
        if (has(l, "in")) ly = 0;
        if (has(l, "out")) ly = 255;
        if (sscanf(l, "to %f", &v) == 1) {
            const int dir = v > from_x ? 1 : -1; int by = 0;
            const char* p = strstr(l, " by "); if (p) by = atoi(p + 4);
            lx = dir > 0 ? (has(l, "walk") ? 190 : 255) : (has(l, "walk") ? 66 : 0);
            if ((x - v) * dir >= 0) { done = true; lx = 128; }
            if (dir * (x - best) > 4) { if (was_still > 60) note("[bot] past it at %.0f %.0f (try %d)\n", x, y, tries); best = x; was_still = 0; if (!detour) tries = 0; }
            else was_still++;
            if (detour > 0) {   /* a wall: walk back, change layer, come again hopping */
                detour--;
                const int back = 40 + 30 * (tries / 3 % 4), t = detour_len - detour;
                if (t < back) lx = 255 - lx;
                else if (t < back + 34) { lx = 128; if (row != to_row && pulse) ly = row < to_row ? 0 : 255; }
                else if ((t - back) % 24 < 14) b |= 0x4000;
            }
            else if (want >= 0 && row != want && was_still < 60) { if (in_step % 70 < 34) lx = 128; if (pulse && lx == 128) ly = row < want ? 0 : 255; }
            else if (jump_left > 0) { b |= 0x4000; jump_left--; }
            else if (was_still == 9 || was_still == 40) jump_left = 14;
            else if (was_still > 75 && !has(l, "stay")) { tries++; to_row = want >= 0 && tries % 3 ? want : (row + 1 + (tries & 1)) % 3; detour = detour_len = 40 + 30 * (tries / 3 % 4) + 34 + 110; was_still = 10; }
            else if (has(l, "hop") && in_step % 26 == 1) jump_left = 14;
            if (was_still > 50 && was_still % 24 > 17 && detour <= 0) b |= 0x2000u;   /* a speech bubble may hold him */
            if (by && in_step > by) { note("[bot] GAVE UP \"%s\" at %.0f %.0f\n", l, x, y); done = true; }
            if (tries == 9 && was_still == 11) note("[bot] STUCK at %.0f %.0f\n", x, y);
        } else if (sscanf(l, "at %f", &v) == 1) {
            const char* p = strstr(l, "jump "); const int jump = p ? atoi(p + 5) : 0; p = strstr(l, " by "); const int by = p ? atoi(p + 4) : 240;
            const float err = v - x; float go = err / 9.0f; if (go > 32) go = 32; if (go < -32) go = -32;
            float push = go * 4.0f + (go - vx) * 9.0f; if (push > 127) push = 127; if (push < -128) push = -128;
            if (fabsf(err) < 25 && fabsf(vx) < 3) push = 0;
            lx = 128 + (int)push; if (lx > 255) lx = 255; if (lx < 0) lx = 0;
            if (in_step <= jump) b |= 0x4000;
            if (want >= 0 && row != want && in_step > jump + 2 && pulse) { ly = row < want ? 0 : 255; lx = 128; }
            was_still = fabsf(err) < 45 && fabsf(vx) < 4 && fabsf(vy) < 4 && (want < 0 || row == want) ? was_still + 1 : 0;
            done = in_step > jump + 6 && was_still > 6;
            if (in_step > by) { note("[bot] GAVE UP \"%s\" at %.0f %.0f\n", l, x, y); done = true; }
        } else if (sscanf(l, "swing %f", &v) == 1) {   /* hang on, push with the swing, let go past x */
            const int dir = has(l, "right") || v > from_x ? 1 : -1; const char* p = strstr(l, " by "); const int by = p ? atoi(p + 4) : 900;
            lx = (fabsf(vx) > 1.5f ? vx > 0 : dir > 0) ? 255 : 0; b |= 0x0800;
            if ((x - v) * dir >= 0 && vx * dir > 0) { b &= ~0x0800u; done = true; }
            if (in_step > by) { note("[bot] GAVE UP \"%s\" at %.0f %.0f\n", l, x, y); done = true; }
        } else if (sscanf(l, "grabat %f %f by %d", &v, &v2, &n) >= 2) {   /* hop towards a thing at x y (from whatever is in the way) until he hangs on it */
            static int held, cool; if (in_step == 1) held = cool = 0;
            const float dx = v - x, dy = v2 - y;
            lx = dx + (-vx * 6) > 20 ? 255 : dx + (-vx * 6) < -20 ? 0 : 128;
            if (jump_left > 0) { b |= 0x4000; jump_left--; cool = 3; } else if (cool > 0) cool--; else if (fabsf(vy) < 4) jump_left = 13;
            if (want >= 0 && row != want && pulse && fabsf(dx) < 900) { lx = 128; ly = row < want ? 0 : 255; }
            if (held ? dy < 170 && fabsf(dx) < 700 : dy < 130 && fabsf(dx) < 130) { held++; b = 0x0800; ly = 128; lx = 128; jump_left = 0; } else held = 0;
            done = held > 45; if (n && in_step > n) { note("[bot] GAVE UP \"%s\" at %.0f %.0f\n", l, x, y); done = true; }
        } else if (float a, c, d, e; sscanf(l, "flytop %f %f %f %f by %d", &a, &c, &d, &e, &n) == 5) {   /* with the jetpack: over the highest thing in this box, then down on it and hold it */
            s_topmax = y - 20; in_box(a, c, d, e, false); s_topmax = 1e9f; static int held; if (in_step == 1) held = 0;
            if (s_topy < -1e8f) { s_topx = (a + c) / 2; s_topy = e; }
            const float dx = s_topx - x, dy = s_topy + (fabsf(dx) < 60 || held ? 95.0f : 210.0f) - y;
            float gx = dx * 1.6f - vx * 14.0f, gy = dy * 1.6f - vy * 14.0f;
            if (gx > 127) gx = 127; if (gx < -128) gx = -128; if (gy > 127) gy = 127; if (gy < -127) gy = -127;
            lx = 128 + (int)gx; ly = 128 - (int)gy; if (lx > 255) lx = 255; if (gy > 110) b |= 0x4000;
            if (fabsf(dx) < 80 && y - s_topy < 190) { b |= 0x0800; held++; }
            done = held > 25; if (n && in_step > n) { note("[bot] GAVE UP \"%s\" at %.0f %.0f, top %.0f %.0f\n", l, x, y, s_topx, s_topy); done = true; }
        } else if (sscanf(l, "fly %f %f by %d", &v, &v2, &n) >= 2) {   /* with the jetpack: steer to x y ("grab": hang on to something, "near <n>": close enough), X for more push */
            const char* p = strstr(l, "near "); const float near_ = p ? (float)atof(p + 5) : 60.0f; const float dx = v - x, dy = v2 - y;
            float gx = dx * 1.6f - vx * 14.0f, gy = dy * 1.6f - vy * 14.0f; if (has(l, "grab")) gy += 60.0f;
            if (gx > 127) gx = 127; if (gx < -128) gx = -128; if (gy > 127) gy = 127; if (gy < -127) gy = -127;
            lx = 128 + (int)gx; ly = 128 - (int)gy; if (lx > 255) lx = 255; if (gy > 110) b |= 0x4000;
            done = fabsf(dx) < near_ && fabsf(dy) < near_;
            if (n && in_step > n) { note("[bot] GAVE UP \"%s\" at %.0f %.0f\n", l, x, y); done = true; }
        } else if (sscanf(l, "jump %d", &n) == 1) { if (in_step <= n) b |= 0x4000; done = in_step > n; }
        else if (sscanf(l, "hold %x %d", &m, &n) == 2) { b |= m; done = in_step > n; }
        else if (!strncmp(l, "row ", 4)) { if (row != want && pulse) ly = row < want ? 0 : 255; done = (row == want && !pulse) || in_step > 120; if (in_step > 120) note("[bot] GAVE UP \"%s\" in row %d\n", l, row); }
        else if (!strcmp(l, "in")) { ly = in_step < 6 ? 0 : 128; done = in_step > 14; }
        else if (!strcmp(l, "out")) { ly = in_step < 6 ? 255 : 128; done = in_step > 14; }
        else if (sscanf(l, "wait %d", &n) == 1) { if (in_step > 70 && in_step % 60 > 52) b |= 0x2000u; done = in_step > n; }   /* O: a speech bubble may hold him */
        else if (sscanf(l, "until %7s %7s %f %d", w, o, &v, &n) >= 3) { const float q = w[0] == 'x' ? x : y; if (has(l, "grab")) b |= 0x0800; done = (o[0] == 'l' ? q < v : q > v) || (n && in_step > n); }
        else if (sscanf(l, "need %7s %7s %f back %d", w, o, &v, &n) >= 3) {   /* did the last move work? if not: again from n lines above, or stop */
            static int at, again; if (has(l, "grab")) b |= 0x0800; const float q = w[0] == 'x' ? x : w[0] == 'y' ? y : (float)row;
            if (o[0] == 'l' ? q < v : o[0] == 'g' ? q > v : q == v) { done = true; at = -1; }
            else {
                if (at != s_at) { at = s_at; again = 0; }
                if (n && again < 9) { again++; note("[bot] RETRY %d \"%s\" at %.0f %.0f row %d\n", again, l, x, y, row); s_at = s_at > n ? s_at - n : 0; in_step = 0; }
                else { note("[bot] STOPPED \"%s\" at %.0f %.0f row %d\n", l, x, y, row); s_at = s_lines; in_step = 0; }
            }
        }
        else if (sscanf(l, "warp %f %f %d", &v, &v2, &n) >= 2) {   /* practice only (LBP_PRACTICE), never in a real play-through; n: hover that long */
            static const bool ok = getenv("LBP_PRACTICE") != nullptr;
            if (ok) { s_wx = v; s_wy = v2; if (!s_warp) s_warp = 1; }
            else note("[bot] warp refused\n");
            if (!ok || (s_warp == 3 && in_step > n) || in_step > 400 + n) { s_warp = 0; done = true; }
        }
        else if (float a, c, d, e; sscanf(l, "things %f %f %f %f", &a, &c, &d, &e) == 4) { note("[bot] %d things\n", in_box(a, c, d, e, true)); done = true; }
        else if (float a, c, d, e; sscanf(l, "ifcount %f %f %f %f gt %f skip %d", &a, &c, &d, &e, &v, &n) == 6) {   /* leave out the next n lines if there are already more than v things in the box */
            const int k = in_box(a, c, d, e, false); note("[bot] count %d\n", k); if (k > v) s_at += n; done = true;
        }
        else if (float a, c, d, e; sscanf(l, "count %f %f %f %f gt %f back %d", &a, &c, &d, &e, &v, &n) == 6) {   /* go on only with more than v things in the box, else again from n lines above */
            const int k = in_box(a, c, d, e, false); note("[bot] count %d\n", k); if (k > v) done = true; else { s_at = s_at > n ? s_at - n : 0; in_step = 0; }
        }
        else if (float a, c, d, e; sscanf(l, "seen %f %f %f %f back %d by %d", &a, &c, &d, &e, &n, &m) >= 5) {   /* go on only if something is in this box right now, else again from n lines above */
            if (in_box(a, c, d, e, false)) done = true; else if (in_step > m) { s_at = s_at > n ? s_at - n : 0; in_step = 0; }
        }
        else if (float a, c, d, e; sscanf(l, "clear %f %f %f %f %d", &a, &c, &d, &e, &n) >= 4) {   /* wait until something that stood in this box has just left it */
            static bool was; const int k = in_box(a, c, d, e, false); if (in_step == 1) was = false;
            if (k > 0) was = true; done = (k == 0 && was) || in_step > (n ? n : 600); if (in_step > (n ? n : 600)) note("[bot] GAVE UP \"%s\"\n", l);
        }
        else if (float a, c, d, e; sscanf(l, "meet %f %f %f %f %d", &a, &c, &d, &e, &n) >= 4) {   /* wait until something has just come into this empty box */
            static bool free_; const int k = in_box(a, c, d, e, false); if (in_step == 1) free_ = false;
            if (!k) free_ = true; done = (k > 0 && free_) || in_step > (n ? n : 600); if (in_step > (n ? n : 600)) note("[bot] GAVE UP \"%s\"\n", l);
        }
        else if (!strncmp(l, "cp", 2)) { s_cp = s_at; done = true; }
        else done = true;
    }
    (void)moved;
    ps3_test_pad_buttons = b; ps3_test_pad_lx = (unsigned char)lx; ps3_test_pad_ly = (unsigned char)ly; ps3_test_pad_on = 1;
    if (done) { s_at++; in_step = 0; }
}
