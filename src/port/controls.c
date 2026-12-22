/* The controller and keyboard layout, from the settings. */
#include "settings.h"
#include "ps3emu/host_options.h"
#include <math.h>
#include <string.h>

#if defined(_WIN32) || defined(LBP_PS5)
#ifdef _WIN32
#include <windows.h>
#else
/* the PS5: a DualSense and no keyboard */
enum { VK_SPACE = 0x20, VK_SHIFT = 0x10, VK_RETURN = 0x0D, VK_BACK = 0x08, VK_LEFT = 0x25, VK_UP, VK_RIGHT, VK_DOWN };
static int GetAsyncKeyState(int key) { (void)key; return 0; }
#include <time.h>
typedef unsigned long long ULONGLONG;
static ULONGLONG GetTickCount64(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (ULONGLONG)t.tv_sec * 1000u + (ULONGLONG)t.tv_nsec / 1000000u;
}
#endif

enum { A = 0x1000, B = 0x2000, X = 0x4000, Y = 0x8000, LB = 0x0100, RB = 0x0200,
       LS = 0x0040, RS = 0x0080, MENU = 0x0010, VIEW = 0x0020,
       UP = 0x0001, DOWN = 0x0002, LEFT = 0x0004, RIGHT = 0x0008 };
enum { P_SELECT = 0x0001, P_L3 = 0x0002, P_R3 = 0x0004, P_START = 0x0008, P_UP = 0x0010, P_RIGHT = 0x0020,
       P_DOWN = 0x0040, P_LEFT = 0x0080, P_L2 = 0x0100, P_R2 = 0x0200, P_L1 = 0x0400, P_R1 = 0x0800,
       P_TRIANGLE = 0x1000, P_CIRCLE = 0x2000, P_CROSS = 0x4000, P_SQUARE = 0x8000 };

/* what a PS3 button can be put on; the order is what settings.ini stores */
const char* const lbp_source_names[] = { "A", "B", "X", "Y", "LB", "RB", "LT", "RT", "Left stick press",
                                         "Right stick press", "Menu", "View", "Nothing" };
const int lbp_source_count = 13;
static const unsigned short k_source[] = { A, B, X, Y, LB, RB, 0, 0, LS, RS, MENU, VIEW, 0 };

/* in the order of LBP_BIND_*, each with its keys */
static const struct { unsigned short ps3; unsigned char key[2]; } k_button[] = {
    { P_CROSS, { 'K', VK_SPACE } }, { P_CIRCLE, { 'L', 0 } }, { P_SQUARE, { 'J', 0 } }, { P_TRIANGLE, { 'I', 0 } },
    { P_L1, { 'U', 0 } }, { P_R1, { 'O', VK_SHIFT } }, { P_L2, { 'Y', 0 } }, { P_R2, { 'P', 0 } },
    { P_L3, { 'Z', 0 } }, { P_R3, { 'X', 0 } }, { P_START, { VK_RETURN, 0 } }, { P_SELECT, { VK_BACK, 0 } },
};

static int down(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

/* A stick as one direction and one length: the dead middle is round, and the
 * rest of the way still reaches from nothing to full. */
static void stick(short x, short y, int dead_percent, int speed_percent, unsigned char* ox, unsigned char* oy)
{
    float fx = (float)x / 32767.0f, fy = (float)y / 32767.0f;
    const float len = sqrtf(fx * fx + fy * fy), dead = (float)dead_percent / 100.0f;
    if (len <= dead || len == 0.0f) { *ox = *oy = 128; return; }
    float to = (len - dead) / (1.0f - dead) * (float)speed_percent / 100.0f;
    if (to > 1.0f) to = 1.0f;
    fx *= to / len; fy *= to / len;
    int vx = 128 + (int)lrintf(fx * 127.0f), vy = 128 - (int)lrintf(fy * 127.0f);
    *ox = (unsigned char)(vx < 0 ? 0 : vx > 255 ? 255 : vx);
    *oy = (unsigned char)(vy < 0 ? 0 : vy > 255 ? 255 : vy);
}

static void map_pad(int port, const ps3_host_pad* pad, ps3_pad_report* out)
{
    static unsigned char held_back[4];   /* pressed in the menu: not the game's until let go */
    const int focus = lbp_game_has_focus();
    if (port < 0 || port > 3) return;
    if (lbp_menu_open()) { held_back[port] = 1; return; }
    unsigned short b = 0;
    unsigned char lt = 0, rt = 0;
    const int swap = lbp_setting(LBP_SWAP_STICKS);
    if (pad->connected) {
        b = pad->buttons; lt = pad->lt; rt = pad->rt;
        const int speed = lbp_setting(LBP_STICK_SPEED);
        unsigned char l[2], r[2];
        stick(pad->lx, pad->ly, lbp_setting(LBP_DEADZONE_L), speed, &l[0], &l[1]);
        stick(pad->rx, pad->ry, lbp_setting(LBP_DEADZONE_R), speed, &r[0], &r[1]);
        memcpy(swap ? &out->rx : &out->lx, l, 2);
        memcpy(swap ? &out->lx : &out->rx, r, 2);
        if ((b & (MENU | VIEW)) == (MENU | VIEW)) held_back[port] = 1;   /* opens the menu */
    }
    {   /* View + Menu opens the settings menu, and fingers seldom press both in the same
         * moment. So Menu (the game's Start) or View (Select) alone reaches the game only
         * after a short wait in which the other didn't join it; a quick tap still arrives,
         * just that much later. Otherwise the first of the two opens the game's own pause
         * screen behind the settings menu. */
        enum { GRACE_MS = 150, TAP_MS = 120 };
        static ULONGLONG solo_since[4], tap_until[4];
        static unsigned short solo[4], tap[4];
        const ULONGLONG ms = GetTickCount64();
        const unsigned short mv = b & (MENU | VIEW);
        if (mv == (MENU | VIEW)) solo[port] = 0, tap[port] = 0;
        else if (mv) {
            if (solo[port] != mv) { solo[port] = mv; solo_since[port] = ms; }
            if (ms - solo_since[port] < GRACE_MS) b &= (unsigned short)~mv;
        } else if (solo[port]) {
            if (ms - solo_since[port] < GRACE_MS) { tap[port] = solo[port]; tap_until[port] = ms + TAP_MS; }
            solo[port] = 0;
        }
        if (tap[port]) {
            if (ms < tap_until[port] && !mv) b |= tap[port];
            else tap[port] = 0;
        }
    }
    unsigned short p = 0;
    if (b & UP) p |= P_UP;
    if (b & DOWN) p |= P_DOWN;
    if (b & LEFT) p |= P_LEFT;
    if (b & RIGHT) p |= P_RIGHT;
    const int keys = port == 0 && focus;
    for (int i = 0; i < (int)(sizeof k_button / sizeof k_button[0]); i++) {
        const int src = lbp_setting((lbp_setting_id)(LBP_BIND_FIRST + i));
        int on = 0, depth = 0;
        if (src == 6) { depth = lt; on = lt > 30; }
        else if (src == 7) { depth = rt; on = rt > 30; }
        else if (src < lbp_source_count && (b & k_source[src])) { on = 1; depth = 255; }
        if (keys && (down(k_button[i].key[0]) || (k_button[i].key[1] && down(k_button[i].key[1])))) {
            on = 1; depth = 255;
        }
        if (on) p |= k_button[i].ps3;
        if (k_button[i].ps3 == P_L2) out->l2 = (unsigned char)depth;
        if (k_button[i].ps3 == P_R2) out->r2 = (unsigned char)depth;
    }
    if (keys) {
        const int x = down('D') - down('A'), y = down('S') - down('W');
        if (x) out->lx = x > 0 ? 255 : 0;
        if (y) out->ly = y > 0 ? 255 : 0;
        const int rx = down(VK_RIGHT) - down(VK_LEFT), ry = down(VK_DOWN) - down(VK_UP);
        if (rx) out->rx = rx > 0 ? 255 : 0;
        if (ry) out->ry = ry > 0 ? 255 : 0;
        if (down('1')) p |= P_UP;
        if (down('2')) p |= P_LEFT;
        if (down('3')) p |= P_DOWN;
        if (down('4')) p |= P_RIGHT;
    }
    if (held_back[port]) {
        if (p || lt > 30 || rt > 30) p = 0, out->l2 = out->r2 = 0;
        else held_back[port] = 0;
    }
    out->buttons = p;
}

void lbp_controls_install(void) { g_ps3_host_options.pad_map = map_pad; }
#else
const char* const lbp_source_names[] = { "Nothing" };
const int lbp_source_count = 1;
void lbp_controls_install(void) { }
#endif
