/* The port's menu and frame counter: a see-through window of their own over the
 * game's, so they need nothing from the renderer.
 *
 * View + Menu on a controller, F1 or Esc on a keyboard. Every change takes
 * effect at once and is kept (settings.c). */
#include "settings.h"
#include "trophies.h"
#include "ps3emu/host_options.h"
#if defined(_WIN32) || defined(LBP_PS5)
#ifdef _WIN32
#include <windows.h>
#include <xinput.h>
#else
#include "../../ps5/menu_ps5.h"   /* the PS5: drawn over the game, read from the DualSense */
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "saves.h"
#include "community.h"
#include "unlock.h"

/* ---- what is on the menu ------------------------------------------------ */

typedef enum { ROW_TOGGLE, ROW_SLIDER, ROW_CHOICE, ROW_BUTTON, ROW_ACTION } row_kind;
typedef struct row {
    row_kind kind;
    const wchar_t* name;
    int id;                     /* the setting */
    int step;                   /* slider */
    const int* values;          /* choice */
    const wchar_t* const* labels;
    int count;
    void (*act)(void);
    const wchar_t* help;
} row;

static const int k_fps[] = { 30, 60, 90, 120, 144, 0 };
static const wchar_t* const k_fps_name[] = { L"30 (original)", L"60 (fast motion)", L"90 (fast motion)", L"120 (fast motion)", L"144 (fast motion)", L"Unlimited (fast motion)" };
static const int k_012[] = { 0, 1, 2 };
static const wchar_t* const k_counter[] = { L"Off", L"Frame rate", L"Frame rate and times" };
static const wchar_t* const k_shape[] = { L"Original 16:9", L"Fill the screen" };

static wchar_t s_note[160];
static int s_quit_asked;

static void act_backup(void)
{
    const int n = lbp_save_backup();
    if (n > 0) swprintf(s_note, 160, L"Save copied to backup %d.", n);
    else wcscpy(s_note, L"There is no save to copy yet.");
}
static void act_restore(void)
{
    wcscpy(s_note, lbp_save_restore_next_start() ? L"The newest backup comes back the next time the game starts."
                                                : L"There is no backup yet.");
}
static void act_defaults(void)
{
    for (int i = 0; i < LBP_SETTING_COUNT; i++)
        lbp_setting_set((lbp_setting_id)i, lbp_setting_default((lbp_setting_id)i));
    wcscpy(s_note, L"Every setting is back to how it started.");
}
static void act_story(void);
/* "Play LittleBigPlanet.exe" reads ..\version.txt at the next start */
#ifndef LBP_PS5
static void act_version(void)
{
#ifdef LBP_V130
    const char* other = "1.01";
#else
    const char* other = "1.30";
#endif
    FILE* f = fopen("..\\version.txt", "wb");
    if (f) { fputs(other, f); fclose(f); }
    swprintf(s_note, 160, f ? L"Version %hs starts the next time you open the game. Each keeps its own save."
                            : L"Couldn't write version.txt next to the game.", other);
}
#endif
static void act_quit(void)
{
    if (!s_quit_asked) {
        s_quit_asked = 1;
        wcscpy(s_note, L"Anything since the last save is lost. Press again to quit.");
        return;
    }
#ifdef LBP_PS5
    lbp_ps5_quit();
#else
    PostMessageA((HWND)rsx_vulkan_window_handle(), WM_CLOSE, 0, 0);
#endif
}

#define TOGGLE(n, id, h)        { ROW_TOGGLE, n, id, 0, NULL, NULL, 0, NULL, h }
#define SLIDER(n, id, st, h)    { ROW_SLIDER, n, id, st, NULL, NULL, 0, NULL, h }
#define CHOICE(n, id, v, l, h)  { ROW_CHOICE, n, id, 0, v, l, (int)(sizeof l / sizeof l[0]), NULL, h }
#define BUTTON(n, id)           { ROW_BUTTON, n, id, 0, NULL, NULL, 0, NULL, L"Left and right pick the button. Two can share one." }
#define ACTION(n, f, h)         { ROW_ACTION, n, 0, 0, NULL, NULL, 0, f, h }

static const int k_size[] = { 75, 100, 150, 200, 300 };
static const wchar_t* const k_size_names[] = { L"960 x 540", L"1280 x 720 (PS3)", L"1920 x 1080", L"2560 x 1440", L"3840 x 2160" };
static const int k_filter[] = { 0, 4, 16 };
static const wchar_t* const k_filter_names[] = { L"PS3", L"Sharp", L"Sharpest" };
static const row k_display[] = {
#ifndef LBP_PS5
    TOGGLE(L"Full screen", LBP_FULLSCREEN, L"Off plays in a window. F11 does the same."),
#endif
    CHOICE(L"Frame rate limit", LBP_FPS_LIMIT, k_fps, k_fps_name,
           L"30 is the right speed. The game moves once per frame, so more frames play it faster."),
    TOGGLE(L"V-Sync", LBP_VSYNC, L"Stops pictures from tearing. Off answers the controller a little sooner."),
#ifdef LBP_V130
    TOGGLE(L"Lighter score bubbles", LBP_NO_BUBBLE_FX, L"No sparkle when you collect a score bubble, for more speed in busy levels. Off is the game's own look."),
    TOGGLE(L"No blur", LBP_NO_BLUR, L"Takes out motion blur and the soft background (depth of field), for a little more speed. Off is the game's own look."),
#endif
    CHOICE(L"Resolution", LBP_RESOLUTION, k_size, k_size_names, L"How finely the game is drawn. Lower is faster and saves battery."),
    CHOICE(L"Distant textures", LBP_TEXTURES, k_filter, k_filter_names, L"Keeps surfaces seen at an angle sharp."),
    CHOICE(L"Picture shape", LBP_STRETCH, k_012, k_shape, L"Filling a screen that isn't 16:9 stretches the picture."),
    CHOICE(L"Counter", LBP_SHOW_FPS, k_012, k_counter, L"Shown in the corner while you play."),
};
static const int k_voice[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14 };
static const wchar_t* const k_voice_names[] = { L"The game's own", L"English", L"Chinese", L"Danish", L"Dutch", L"Finnish", L"French", L"German",
    L"Italian", L"Japanese", L"Korean", L"Norwegian", L"Portuguese", L"Spanish", L"Swedish" };   /* as in voices.c */
static const row k_sound[] = {
    SLIDER(L"Everything", LBP_VOLUME, 5, L"The whole game, films too."),
    CHOICE(L"Voice language", LBP_VOICE_LANGUAGE, k_voice, k_voice_names, L"The narrator and the films, from the next start. Your disc must have that language, as the European one does; if not, you hear the usual one."),
#ifndef LBP_V130   /* not found in 1.30 yet */
    SLIDER(L"Music", LBP_MUSIC, 5, L"The songs in the levels and the Pod."),
    SLIDER(L"Effects", LBP_EFFECTS, 5, L"Jumps, grabs, Popit and machines."),
    SLIDER(L"Surroundings", LBP_AMBIENCE, 5, L"Wind, birds and other background sounds."),
    SLIDER(L"Voices", LBP_VOICES, 5, L"The narrator, speech bubbles and tutorial films."),
#endif
};
static const row k_controls[] = {
    BUTTON(L"Jump  (Cross)", LBP_BIND_CROSS), BUTTON(L"Back  (Circle)", LBP_BIND_CIRCLE),
    BUTTON(L"Popit  (Square)", LBP_BIND_SQUARE), BUTTON(L"Triangle", LBP_BIND_TRIANGLE),
    BUTTON(L"Grab  (R1)", LBP_BIND_R1), BUTTON(L"L1", LBP_BIND_L1),
    BUTTON(L"Right arm  (R2)", LBP_BIND_R2), BUTTON(L"Left arm  (L2)", LBP_BIND_L2),
    BUTTON(L"L3", LBP_BIND_L3), BUTTON(L"R3", LBP_BIND_R3),
    BUTTON(L"Start", LBP_BIND_START), BUTTON(L"Select", LBP_BIND_SELECT),
    TOGGLE(L"Swap the sticks", LBP_SWAP_STICKS, L"Walk with the right stick."),
    SLIDER(L"Left stick dead zone", LBP_DEADZONE_L, 5, L"Raise it if your character walks on their own."),
    SLIDER(L"Right stick dead zone", LBP_DEADZONE_R, 5, L"How far the stick moves before the game notices."),
    SLIDER(L"Stick sensitivity", LBP_STICK_SPEED, 10, L"Above 100% reaches full speed sooner."),
    SLIDER(L"Vibration", LBP_RUMBLE, 10, L"0% turns it off."),
#ifndef LBP_PS5   /* the pad's motion isn't read there yet */
    SLIDER(L"Tilt to move the head", LBP_TILT, 10, L"DualSense: how far the head follows the pad. 100% is like a PS3, 200% is twice that, 0% turns it off."),
#endif
};
static const row k_cheats[] = {
    SLIDER(L"Game speed", LBP_GAME_SPEED, 25, L"Slow motion or fast forward."),
    TOGGLE(L"Infinite lives", LBP_LIVES, L"Checkpoints never run out."),
    TOGGLE(L"Nothing hurts you", LBP_INVINCIBLE, L"Fire, gas, spikes and electricity. Retry in the Popit still works."),
    SLIDER(L"Jump strength", LBP_JUMP, 25, L"200% jumps like on the moon."),
    SLIDER(L"Walking speed", LBP_WALK_SPEED, 25, L"How fast your character runs."),
    TOGGLE(L"Hold jump to fly", LBP_FLY, L"Rise for as long as you hold jump."),
    TOGGLE(L"Free camera", LBP_FREE_CAMERA, L"The right stick moves the view, L2 and R2 zoom out and in. Off puts it back on your character."),
#if defined(LBP_V130) && !defined(LBP_PS5)   /* runs the PC's Java tool: done on the PC, the save then brought over */
    TOGGLE(L"Unlock all items", LBP_UNLOCK_ALL, L"Every material, object, sticker, decoration and background in your Popit, story progress untouched. Turning it off takes back only what it added. Happens the next time the game starts."),
#endif
    TOGGLE(L"Bigger thermometer", LBP_UNLIMITED_THERMO, L"Create mode: four times the things, shapes, stickers and switches before the thermometer fills. Memory limits stay, so the warning still comes when a level really is too big."),
#ifndef LBP_V130   /* not found in 1.30 yet; and 1.30 puts a place that is set back where it was */
    TOGGLE(L"Walk through walls", LBP_NOCLIP, L"No-clip: the left stick moves you anywhere, through walls and in the air. For looking around and getting unstuck."),
    TOGGLE(L"Open every story level", LBP_ALL_LEVELS, L"Levels you haven't reached yet can be played. Off locks them again."),
    TOGGLE(L"Hide the score and timers", LBP_HIDE_HUD, L"For clean pictures."),
#endif
};
static const row k_game[] = {
    TOGGLE(L"Skip the opening films", LBP_SKIP_FILMS, L"Goes straight to the game from the next start."),
    TOGGLE(L"Show trophies as you win them", LBP_TROPHY_POPUP, L"A note in the corner for a few seconds. The Trophies page lists them all."),
#ifndef LBP_PS5
    TOGGLE(L"Pause while this menu is open", LBP_PAUSE_IN_MENU, L"The game waits until you close the menu, so nothing happens to you meanwhile."),
    TOGGLE(L"Pause in the background", LBP_PAUSE_UNFOCUSED, L"The game waits while another window is in front."),
    TOGGLE(L"Mute in the background", LBP_MUTE_UNFOCUSED, L"No sound while another window is in front."),
#endif
#ifndef LBP_PS5   /* a PS5 app holds one version */
    ACTION(L"Switch game version", act_version,
#ifdef LBP_V130
           L"Playing 1.30 (the last update). Choose this for the original 1.01 next time."),
#else
           L"Playing 1.01 (as on the disc). Choose this for the 1.30 update next time: newer community levels."),
#endif
#endif
#ifdef LBP_PS5
    ACTION(L"Back up the save now", act_backup, L"Keeps a copy of your progress on this PS5."),
#else
    ACTION(L"Back up the save now", act_backup, L"Keeps a copy of your progress on this PC."),
#endif
    ACTION(L"Bring back the newest backup", act_restore, L"Happens at the next start. The save it replaces is kept too."),
    ACTION(L"Reset every setting", act_defaults, L"Your save isn't touched."),
    ACTION(L"Back to the story", act_story, L"After a community level. The game restarts with your own save."),
    ACTION(L"Quit the game", act_quit, L"Save from the Pod first."),
};

/* Levels has a list of its own in place of rows (count 0) */
static const struct { const wchar_t* name; const row* rows; int count; } k_tabs[] = {
    { L"Display", k_display, (int)(sizeof k_display / sizeof *k_display) },
    { L"Sound", k_sound, (int)(sizeof k_sound / sizeof *k_sound) },
    { L"Controls", k_controls, (int)(sizeof k_controls / sizeof *k_controls) },
    { L"Cheats", k_cheats, (int)(sizeof k_cheats / sizeof *k_cheats) },
    { L"Levels", NULL, 0 },
    { L"Trophies", NULL, -1 },
    { L"Game", k_game, (int)(sizeof k_game / sizeof *k_game) },
};
#define LEVELS (!k_tabs[s_tab].rows && !k_tabs[s_tab].count)
#define TROPHIES (!k_tabs[s_tab].rows && k_tabs[s_tab].count < 0)
#define TABS   ((int)(sizeof k_tabs / sizeof *k_tabs))
#define SHOWN  8                /* rows on the panel at once */

/* ---- state -------------------------------------------------------------- */

static volatile LONG s_open;
static volatile LONG s_redraw;   /* a click changed something */
static int s_tab, s_at[8], s_top[8];
static char s_search[40];
static int rows_here(void);
#ifndef LBP_PS5
static HWND s_hwnd;

int lbp_menu_open(void) { return s_open != 0; }
/* the window is there and something else is in front of it */
int lbp_game_in_background(void)
{
    HWND game = (HWND)rsx_vulkan_window_handle();
    return game && GetForegroundWindow() != game;
}

int lbp_game_has_focus(void)
{
    HWND game = (HWND)rsx_vulkan_window_handle();
    return game && GetForegroundWindow() == game;
}
#endif

static int choice_index(const row* r)
{
    const int v = lbp_setting((lbp_setting_id)r->id);
    for (int i = 0; i < r->count; i++) if (r->values[i] == v) return i;
    return 0;
}

static void change(const row* r, int by, int wrap)
{
    if (r->kind == ROW_ACTION) return;
    const lbp_setting_id id = (lbp_setting_id)r->id;
    int v = lbp_setting(id);
    switch (r->kind) {
    case ROW_TOGGLE: v = wrap ? !v : by > 0; break;
    case ROW_SLIDER: v += by * r->step; break;
    case ROW_CHOICE: {
        int i = choice_index(r) + by;
        i = wrap ? (i + r->count) % r->count : i < 0 ? 0 : i >= r->count ? r->count - 1 : i;
        v = r->values[i];
        break; }
    case ROW_BUTTON: v = (v + by + lbp_source_count) % lbp_source_count; break;
    default: break;
    }
    if (v != lbp_setting(id)) lbp_setting_set(id, v);
    s_note[0] = 0;
}

static void press(const row* r)
{
    if (r->kind == ROW_ACTION) r->act();
    else if (r->kind != ROW_SLIDER) change(r, 1, 1);
}

static int rows_here(void) { return LEVELS ? lbp_levels_count() : TROPHIES ? lbp_trophy_count() : k_tabs[s_tab].count; }

static int s_want_last;     /* the Levels page goes to the level chosen last as soon as it is found */
static void move_to(int to)
{
    s_want_last = 0;
    const int n = rows_here();
    if (!n) { s_at[s_tab] = s_top[s_tab] = 0; return; }
    s_at[s_tab] = (to + n) % n;
    if (s_at[s_tab] < s_top[s_tab]) s_top[s_tab] = s_at[s_tab];
    if (s_at[s_tab] >= s_top[s_tab] + SHOWN) s_top[s_tab] = s_at[s_tab] - SHOWN + 1;
    s_note[0] = 0;
    s_quit_asked = 0;
}

/* ---- the Levels page ---- */

static void press_level(void)
{
    const lbp_level* lv = lbp_levels_at(s_at[s_tab]);
    s_note[0] = 0;
    if (!lv) return;
    if (!lbp_level_is_ready(lv)) { lbp_level_get(lv); return; }
    if (lbp_level_play(lv)) PostMessageA((HWND)rsx_vulkan_window_handle(), WM_CLOSE, 0, 0);
}
static void act_story(void)
{
    if (!lbp_level_playing()) { wcscpy(s_note, L"You are in the story already."); return; }
    if (lbp_level_play(NULL)) PostMessageA((HWND)rsx_vulkan_window_handle(), WM_CLOSE, 0, 0);
}
/* Y: the search spelled with the stick, for when there is no keyboard */
static int s_spell;
static void search_now(void)
{
    s_want_last = 0;
    lbp_levels_search(s_search);
    for (int i = 0; i < TABS; i++) if (!k_tabs[i].rows) s_at[i] = s_top[i] = 0;
    s_note[0] = 0;
}
static void spell(int by, int more)
{
    static const char k_letters[] = "abcdefghijklmnopqrstuvwxyz0123456789 ";
    const int kinds = (int)sizeof k_letters - 1;
    size_t n = strlen(s_search);
    if (more > 0) { if (n + 1 < sizeof s_search) { s_search[n] = 'a'; s_search[n + 1] = 0; } }
    else if (more < 0) { if (n) s_search[n - 1] = 0; }
    else if (n) {
        const char* at = strchr(k_letters, s_search[n - 1]);
        s_search[n - 1] = k_letters[((at ? (int)(at - k_letters) : 0) + by + kinds) % kinds];
    } else strcpy(s_search, "a");
    search_now();
}
static volatile LONG s_typed[16];   /* keys for the search, oldest first */
static volatile LONG s_typed_in;
static int type_search(void)
{
    static LONG out;
    int changed = 0;
    for (; out != s_typed_in; out++) {
        const int c = (int)s_typed[out & 15];
        const size_t n = strlen(s_search);
        if (c == 8) { if (n) s_search[n - 1] = 0; }
        else if (n + 1 < sizeof s_search) { s_search[n] = (char)c; s_search[n + 1] = 0; }
        changed = 1;
    }
    if (changed) search_now();
    return changed;
}

/* the Levels page opens on the level chosen last, when the search would show it (#10) */
static void at_last_level(void) { s_want_last = LEVELS && lbp_level_last()[0]; }
static void go_to_last(void)
{
    const int at = s_want_last ? lbp_levels_last() : -1;
    if (at >= 0) move_to(at);
    else if (!lbp_levels_busy()) s_want_last = 0;
}
/* the list is looked through in the background: whether the Levels page has something new to show */
static int levels_news(void)
{
    static int was_busy; static ULONGLONG at;
    if (!s_open || !LEVELS) { was_busy = 0; return 0; }
    const int busy = lbp_levels_busy();
    if (busy == was_busy && (!busy || GetTickCount64() - at < 200)) return 0;
    was_busy = busy; at = GetTickCount64();
    return 1;
}
static void show_tab(int t) { s_spell = 0; s_tab = (t + TABS) % TABS; s_note[0] = 0; s_quit_asked = 0; at_last_level(); }

/* ---- drawing ------------------------------------------------------------ */

typedef struct { float r, g, b, a; } ink;
static const ink PAPER = { 0.105f, 0.090f, 0.082f, 0.94f }, CARD = { 0.190f, 0.160f, 0.140f, 1.0f },
                 WHITE = { 0.975f, 0.945f, 0.890f, 1.0f }, SOFT = { 0.760f, 0.700f, 0.620f, 1.0f },
                 ACCENT = { 0.965f, 0.545f, 0.150f, 1.0f }, DARK = { 0.105f, 0.090f, 0.082f, 1.0f },
                 TRACK = { 0.330f, 0.285f, 0.250f, 1.0f }, FAINT = { 0.105f, 0.090f, 0.082f, 0.35f };

#ifdef LBP_PS5
typedef struct { uint32_t* px; int w, h; } surface;
static surface s_canvas;
static float s_scale;

static int resize(surface* c, int w, int h)
{
    if (c->px && c->w == w && c->h == h) return 1;
    free(c->px);
    c->px = (uint32_t*)calloc((size_t)w * (size_t)h, 4);
    c->w = w; c->h = h;
    return c->px != NULL;
}
#else
typedef struct { HDC dc; HBITMAP bmp; uint32_t* px; int w, h; } surface;
static surface s_canvas, s_glyphs;
static float s_scale;

static int resize(surface* c, int w, int h)
{
    if (c->px && c->w == w && c->h == h) return 1;
    if (c->dc) DeleteDC(c->dc);
    if (c->bmp) DeleteObject(c->bmp);
    BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB } };
    c->px = NULL;
    c->dc = CreateCompatibleDC(NULL);
    c->bmp = CreateDIBSection(c->dc, &bi, DIB_RGB_COLORS, (void**)&c->px, NULL, 0);
    c->w = w; c->h = h;
    if (!c->bmp) { c->px = NULL; return 0; }
    SelectObject(c->dc, c->bmp);
    return 1;
}

#endif

static void blend(int x, int y, ink c, float cover)
{
    if (x < 0 || y < 0 || x >= s_canvas.w || y >= s_canvas.h) return;
    uint32_t* p = &s_canvas.px[y * s_canvas.w + x];
    const float a = c.a * cover, keep = 1.0f - a;
    const uint32_t d = *p;
    const uint32_t oa = (uint32_t)(a * 255.0f + (float)(d >> 24) * keep + 0.5f),
                   or = (uint32_t)(c.r * a * 255.0f + (float)(d >> 16 & 255) * keep + 0.5f),
                   og = (uint32_t)(c.g * a * 255.0f + (float)(d >> 8 & 255) * keep + 0.5f),
                   ob = (uint32_t)(c.b * a * 255.0f + (float)(d & 255) * keep + 0.5f);
    *p = oa << 24 | or << 16 | og << 8 | ob;
}

/* sizes in 720ths of the window's height, like everything below */
static void box(float x, float y, float w, float h, float round, ink c)
{
    x *= s_scale; y *= s_scale; w *= s_scale; h *= s_scale; round *= s_scale;
    const float cx = x + w / 2, cy = y + h / 2, hx = w / 2 - round, hy = h / 2 - round;
    for (int py = (int)y; py <= (int)(y + h); py++)
        for (int px = (int)x; px <= (int)(x + w); px++) {
            const float dx = fabsf((float)px + 0.5f - cx) - hx, dy = fabsf((float)py + 0.5f - cy) - hy;
            const float ox = dx > 0 ? dx : 0, oy = dy > 0 ? dy : 0, in = dx > dy ? dx : dy;
            const float d = (ox > 0 || oy > 0 ? sqrtf(ox * ox + oy * oy) : (in < 0 ? in : 0)) - round;
            if (d < 0.5f) blend(px, py, c, d < -0.5f ? 1.0f : 0.5f - d);
        }
}

#ifdef LBP_PS5
#include "../../ps5/menu_ps5_draw.inc"
#else
static HFONT font(float size, int bold)
{
    static struct { int px, bold; HFONT f; } cache[16];
    static int n;
    const int px = (int)(size * s_scale + 0.5f);
    for (int i = 0; i < 16; i++) if (cache[i].f && cache[i].px == px && cache[i].bold == bold) return cache[i].f;
    const int i = n++ % 16;
    if (cache[i].f) DeleteObject(cache[i].f);
    cache[i].px = px; cache[i].bold = bold;
    cache[i].f = CreateFontW(-px, 0, 0, 0, bold ? FW_BOLD : FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS,
                             CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    return cache[i].f;
}

/* align: 0 left of x, 1 centred on it, 2 ending there; y is the middle. Returns the width. */
static float text(float x, float y, float size, int bold, int align, ink c, const wchar_t* s)
{
    const int len = (int)wcslen(s);
    SIZE e;
    HFONT f = font(size, bold);
    if (!s_glyphs.px && !resize(&s_glyphs, 1024, 96)) return 0;
    HGDIOBJ was = SelectObject(s_glyphs.dc, f);
    GetTextExtentPoint32W(s_glyphs.dc, s, len, &e);
    if (e.cx + 4 > s_glyphs.w || e.cy > s_glyphs.h) {
        SelectObject(s_glyphs.dc, was);
        if (!resize(&s_glyphs, e.cx + 256, e.cy + 32)) return 0;
        was = SelectObject(s_glyphs.dc, f);
    }
    RECT r = { 0, 0, e.cx + 4, e.cy };
    FillRect(s_glyphs.dc, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
    SetBkMode(s_glyphs.dc, TRANSPARENT);
    SetTextColor(s_glyphs.dc, RGB(255, 255, 255));
    TextOutW(s_glyphs.dc, 0, 0, s, len);
    GdiFlush();
    const int left = (int)(x * s_scale) - (align == 1 ? e.cx / 2 : align == 2 ? e.cx : 0),
              top = (int)(y * s_scale) - e.cy / 2;
    for (int py = 0; py < e.cy; py++)
        for (int px = 0; px < e.cx + 4; px++) {
            const uint32_t g = s_glyphs.px[py * s_glyphs.w + px] >> 8 & 255;
            if (g) blend(left + px, top + py, c, (float)g / 255.0f);
        }
    SelectObject(s_glyphs.dc, was);
    return (float)e.cx / s_scale;
}

/* with a DualShock 4 or DualSense plugged in (cellPad reads them as Xbox pads), an Xbox button's
 * PlayStation name; any other name stays */
extern int ps3_pad_playstation(void);
static const char* ps_name(const char* name)
{
    static const char* const map[][2] = {
        { "A", "Cross" }, { "B", "Circle" }, { "X", "Square" }, { "Y", "Triangle" }, { "LB", "L1" }, { "RB", "R1" },
        { "LT", "L2" }, { "RT", "R2" }, { "Left stick press", "L3" }, { "Right stick press", "R3" },
        { "Menu", "Options" }, { "View", "Share" } };
    if (!ps3_pad_playstation()) return name;
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
        if (!strcmp(name, map[i][0])) return map[i][1];
    return name;
}

/* a button as it looks on an Xbox controller (or a PlayStation one: ps_name); returns its width */
static float glyph_width(const char* name)
{
    name = ps_name(name);
    return strlen(name) == 1 ? 24.0f : 18.0f + 8.6f * (float)strlen(name);
}
static float glyph(float x, float y, const char* name)
{
    static const struct { const char* n; ink c; } ps[] = {
        { "Cross", { 0.400f, 0.560f, 0.950f, 1 } }, { "Circle", { 0.930f, 0.330f, 0.330f, 1 } },
        { "Square", { 0.880f, 0.500f, 0.780f, 1 } }, { "Triangle", { 0.300f, 0.780f, 0.640f, 1 } } };
    name = ps_name(name);
    static const struct { const char* n; ink c; } face[] = {
        { "A", { 0.420f, 0.750f, 0.270f, 1 } }, { "B", { 0.890f, 0.260f, 0.230f, 1 } },
        { "X", { 0.220f, 0.530f, 0.900f, 1 } }, { "Y", { 0.960f, 0.750f, 0.180f, 1 } } };
    const float wide = glyph_width(name);
    wchar_t w[32];
    int i = 0;
    for (; name[i] && i < 31; i++) w[i] = (wchar_t)name[i];
    w[i] = 0;
    for (i = 0; i < 4; i++)
        if (!strcmp(name, ps[i].n)) {
            box(x, y - 12, wide, 24, 12, ps[i].c);
            text(x + wide / 2, y, 15, 1, 1, DARK, w);
            return wide;
        }
    for (i = 0; i < 4; i++)
        if (!strcmp(name, face[i].n)) {
            box(x, y - 12, 24, 24, 12, face[i].c);
            text(x + 12, y, 16, 1, 1, DARK, w);
            return wide;
        }
    box(x, y - 12, wide, 24, 7, TRACK);
    text(x + wide / 2, y, 15, 1, 1, WHITE, w);
    return wide;
}
#endif

static volatile LONG s_kb;   /* 1: the keyboard or mouse was used last, so the hints show keys */
#define PANEL_W 820.0f
#define PANEL_H 560.0f
#define ROW_H   42.0f
static float panel_x(void) { return ((float)s_canvas.w / s_scale - PANEL_W) / 2; }
static float panel_y(void) { return ((float)s_canvas.h / s_scale - PANEL_H) / 2; }
static float rows_y(void)  { return panel_y() + 118; }

static void draw_row(const row* r, float x, float y, float w, int on)
{
    const ink fg = on ? DARK : WHITE;
    box(x, y, w, ROW_H - 5, 9, on ? ACCENT : CARD);
    const float mid = y + (ROW_H - 5) / 2, right = x + w - 18;
    text(x + 18, mid, 19, 0, 0, fg, r->name);
    if (r->kind == ROW_ACTION) return;
    const int v = lbp_setting((lbp_setting_id)r->id);
    if (r->kind == ROW_SLIDER) {
        wchar_t s[16];
        int lo = 0, hi = 100;
        if (r->id == LBP_DEADZONE_L || r->id == LBP_DEADZONE_R) hi = 60;
        if (r->id == LBP_STICK_SPEED) lo = 50, hi = 200;
        if (r->id == LBP_GAME_SPEED) lo = 25, hi = 200;
        if (r->id == LBP_JUMP || r->id == LBP_WALK_SPEED) lo = 50, hi = 300;
        const float tw = 190, tx = right - 62 - tw, part = (float)(v - lo) / (float)(hi - lo);
        box(tx, mid - 4, tw, 8, 4, on ? FAINT : TRACK);
        if (part > 0) box(tx, mid - 4, tw * part < 8 ? 8 : tw * part, 8, 4, on ? DARK : ACCENT);
        box(tx + tw * part - 8, mid - 8, 16, 16, 8, on ? DARK : WHITE);
        swprintf(s, 16, L"%d%%", v);
        text(right, mid, 18, 1, 2, fg, s);
        return;
    }
    if (r->kind == ROW_TOGGLE) {
        box(right - 46, mid - 12, 46, 24, 12, v ? (on ? DARK : ACCENT) : (on ? FAINT : TRACK));
        box(right - (v ? 21 : 43), mid - 9, 18, 18, 9, v && on ? ACCENT : WHITE);
        return;
    }
    float tw;
    if (r->kind == ROW_BUTTON) {
        tw = glyph_width(lbp_source_names[v]);
        glyph(right - 30 - tw, mid, lbp_source_names[v]);
    } else tw = text(right - 30, mid, 18, 1, 2, fg, r->labels[choice_index(r)]);
    if (on) {
        text(right, mid - 1, 20, 1, 2, fg, L"\x203A");
        text(right - 44 - tw, mid - 1, 20, 1, 2, fg, L"\x2039");
    }
}

#ifndef LBP_PS5
/* as much of s as fits */
static void fit(float x, float y, float size, int bold, int align, ink c, const char* utf8, float wide)
{
    wchar_t s[200];
    SIZE e;
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, s, 198);
    s[n > 0 ? n - 1 : 197] = 0;
    if (!s_glyphs.px && !resize(&s_glyphs, 1024, 96)) return;
    HGDIOBJ was = SelectObject(s_glyphs.dc, font(size, bold));
    int len = (int)wcslen(s), cut = len;
    while (cut > 0 && GetTextExtentPoint32W(s_glyphs.dc, s, cut, &e) && (float)e.cx > wide * s_scale) cut -= cut > 40 ? 4 : 1;
    SelectObject(s_glyphs.dc, was);
    if (cut < len) { if (cut > 1) cut--; s[cut] = L'\x2026'; s[cut + 1] = 0; }
    text(x, y, size, bold, align, c, s);
}
#endif

static void draw_levels(float px, float py)
{
    go_to_last();
    const int busy = lbp_levels_busy(), n = rows_here(), top = s_top[s_tab];
    const char* last = lbp_level_last();
    wchar_t say[160];
    if (!n && busy) text(px + PANEL_W / 2, rows_y() + 120, 20, 1, 1, SOFT, L"Looking...");
    else if (!n) {
        text(px + PANEL_W / 2, rows_y() + 120, 20, 1, 1, SOFT, s_search[0] ? L"Nothing has that name." : L"There is no list of levels yet.");
        if (!s_search[0]) text(px + PANEL_W / 2, rows_y() + 152, 16, 0, 1, SOFT, 
#ifdef LBP_PS5
            L"Run the PC tool again and say yes to community levels, then copy the levels folder here."
#else
            L"Run \x201CGet Community Levels.bat\x201D beside Play LittleBigPlanet: one click."
#endif
            );
    }
    for (int i = top; i < n && i < top + SHOWN; i++) {
        const lbp_level* lv = lbp_levels_at(i);
        if (!lv) break;             /* a new search has just begun */
        const int on = i == s_at[s_tab];
        const float y = rows_y() + ROW_H * (float)(i - top), mid = y + (ROW_H - 5) / 2, right = px + PANEL_W - 32 - 18;
        wchar_t hearts[24];
        box(px + 32, y, PANEL_W - 64, ROW_H - 5, 9, on ? ACCENT : CARD);
        /* the level chosen last: a triangle before its name (#10) */
        const int chosen = last[0] && !strcmp(lv->root, last);
        if (chosen) text(px + 48, mid, 16, 1, 0, on ? DARK : ACCENT, L"\x25B6");
        fit(px + (chosen ? 72 : 50), mid, 19, 0, 0, on ? DARK : WHITE, lv->name, chosen ? 398 : 420);
        fit(right - 90, mid, 16, 0, 2, on ? DARK : SOFT, lv->author, 170);
        swprintf(hearts, 24, L"\x2665 %d", lv->hearts);
        text(right, mid, 16, 1, 2, on ? DARK : ACCENT, hearts);
    }
    if (s_spell) {
        text(px + 32, py + PANEL_H - 78, 16, 0, 0, ACCENT, L"Up and down: change the letter.  Right: next letter.  Left: take one away.  A: done.");
        say[0] = 0;
    }
    const int how = s_spell ? LBP_LV_IDLE : lbp_level_state(say, 160);
    const lbp_level* lv = lbp_levels_at(s_at[s_tab]);
    if (how != LBP_LV_IDLE && say[0] && !(how == LBP_LV_READY && !lbp_level_is_ready(lv)))
        text(px + 32, py + PANEL_H - 78, 16, 0, 0, ACCENT, say);
    else if (lv && !s_spell && last[0] && !strcmp(lv->root, last))
        text(px + 32, py + PANEL_H - 78, 16, 0, 0, ACCENT, L"\x25B6 The level you chose last.");
    else if (lv && !s_spell) fit(px + 32, py + PANEL_H - 78, 16, 0, 0, SOFT, lv->about[0] ? lv->about : "No description.", PANEL_W - 64);
    wchar_t s[120];
    if (s_search[0]) swprintf(s, 120, L"\x201C%hs\x201D   %d found%ls", s_search, n, busy ? L"..." : L"");
    else swprintf(s, 120, L"%d levels%ls", n, busy ? L"..." : L"");
    text(px + PANEL_W - 32, py + 38, 17, 0, 2, s_search[0] ? ACCENT : SOFT, s);
}

static void draw_trophies(float px, float py)
{
    const int n = rows_here(), top = s_top[s_tab];
    if (!n) {
        text(px + PANEL_W / 2, rows_y() + 120, 20, 1, 1, SOFT, L"The game's list of trophies wasn't found.");
        return;
    }
    static const ink GOLD = { 0.95f, 0.76f, 0.25f, 1.0f };
    for (int i = top; i < n && i < top + SHOWN; i++) {
        const lbp_trophy* t = lbp_trophy_at(i);
        const int on = i == s_at[s_tab], won = lbp_trophy_won(t->id);
        const float y = rows_y() + ROW_H * (float)(i - top), mid = y + (ROW_H - 5) / 2, right = px + PANEL_W - 32 - 18;
        box(px + 32, y, PANEL_W - 64, ROW_H - 5, 9, on ? ACCENT : CARD);
        text(px + 50, mid, 19, 1, 0, on ? DARK : won ? GOLD : SOFT, won ? L"\x2605" : L"\x2606");
        text(px + 82, mid, 19, 0, 0, on ? DARK : won ? WHITE : SOFT, t->name);
        const wchar_t* grade = t->grade == 'P' ? L"Platinum" : t->grade == 'G' ? L"Gold" : t->grade == 'S' ? L"Silver" : L"Bronze";
        text(right, mid, 16, 0, 2, on ? DARK : SOFT, grade);
    }
    const lbp_trophy* t = lbp_trophy_at(s_at[s_tab]);
    if (t) text(px + 32, py + PANEL_H - 78, 16, 0, 0, SOFT, t->detail);
    wchar_t s[64];
    swprintf(s, 64, L"%d of %d won", lbp_trophies_won(), n);
    text(px + PANEL_W - 32, py + 38, 17, 0, 2, SOFT, s);
}

static void draw_toast(const wchar_t* say)
{
    memset(s_canvas.px, 0, (size_t)s_canvas.w * (size_t)s_canvas.h * 4);
    box(0, 0, (float)s_canvas.w / s_scale - 1, (float)s_canvas.h / s_scale - 1, 12, (ink){ 0.05f, 0.045f, 0.04f, 0.85f });
    text((float)s_canvas.w / s_scale / 2, (float)s_canvas.h / s_scale / 2, 19, 1, 1, WHITE, say);
}

static void draw_menu(void)
{
    const float px = panel_x(), py = panel_y();
    for (int i = 0; i < s_canvas.w * s_canvas.h; i++) s_canvas.px[i] = 0x70000000u;   /* the game behind, dimmed */
    box(px, py, PANEL_W, PANEL_H, 22, PAPER);
    text(px + 32, py + 36, 26, 1, 0, WHITE, L"Settings");
    if (lbp_level_playing() && k_tabs[s_tab].rows) {
        char now[400] = "First Steps is now: ";
        WideCharToMultiByte(CP_UTF8, 0, lbp_level_playing(), -1, now + strlen(now), 360, NULL, NULL);
        fit(px + PANEL_W - 32, py + 38, 17, 0, 2, ACCENT, now, 520);
    }
    const float tw = (PANEL_W - 64) / (float)TABS;
    for (int t = 0; t < TABS; t++) {
        const float tx = px + 32 + tw * (float)t;
        text(tx + tw / 2, py + 80, 19, 1, 1, t == s_tab ? ACCENT : SOFT, k_tabs[t].name);
        box(tx + 8, py + 98, tw - 16, t == s_tab ? 4 : 2, 1, t == s_tab ? ACCENT : TRACK);
    }
    const row* rows = k_tabs[s_tab].rows;
    const int n = rows_here(), top = s_top[s_tab];
    if (LEVELS) draw_levels(px, py);
    if (TROPHIES) draw_trophies(px, py);
    for (int i = top; rows && i < n && i < top + SHOWN; i++)
        draw_row(&rows[i], px + 32, rows_y() + ROW_H * (float)(i - top), PANEL_W - 64, i == s_at[s_tab]);
    if (n > SHOWN) {
        float h = ROW_H * SHOWN - 5, part = h * SHOWN / (float)n;
        if (part < 16) part = 16;
        box(px + PANEL_W - 20, rows_y(), 5, h, 2.5f, TRACK);
        box(px + PANEL_W - 20, rows_y() + (h - part) * (float)top / (float)(n - SHOWN), 5, part, 2.5f, SOFT);
    }
    if (rows) text(px + 32, py + PANEL_H - 78, 16, 0, 0, s_note[0] ? ACCENT : SOFT, s_note[0] ? s_note : rows[s_at[s_tab]].help);
    float x = px + 32;
    const float y = py + PANEL_H - 36;
    if (s_kb) {   /* the last thing used was the keyboard or the mouse: its keys, not the pad's */
        if (LEVELS) { x += glyph(x, y, "PgUp") + 6; x += glyph(x, y, "PgDn") + 8; }
        else { x += glyph(x, y, "Q") + 6; x += glyph(x, y, "E") + 8; }
        x += text(x, y, 16, 0, 0, SOFT, L"Page") + 26;
        x += glyph(x, y, "Enter") + 8; x += text(x, y, 16, 0, 0, SOFT, L"Choose") + 26;
        if (!TROPHIES) { x += glyph(x, y, "Del") + 8; x += text(x, y, 16, 0, 0, SOFT, rows ? L"Original value" : L"Surprise me") + 26; }
        if (LEVELS) x += text(x, y, 16, 0, 0, SOFT, L"Type to search") + 26;
        x += glyph(x, y, "Esc") + 8; text(x, y, 16, 0, 0, SOFT, rows ? L"Back to the game" : L"Back");
        return;
    }
    x += glyph(x, y, "LB") + 6; x += glyph(x, y, "RB") + 8; x += text(x, y, 16, 0, 0, SOFT, L"Page") + 26;
    x += glyph(x, y, "A") + 8; x += text(x, y, 16, 0, 0, SOFT, L"Choose") + 26;
    if (!TROPHIES) { x += glyph(x, y, "X") + 8; x += text(x, y, 16, 0, 0, SOFT, rows ? L"Original value" : L"Surprise me") + 26; }
    if (LEVELS) { x += glyph(x, y, "Y") + 8; x += text(x, y, 16, 0, 0, SOFT, L"Search (or type)") + 26; }
    x += glyph(x, y, "B") + 8; text(x, y, 16, 0, 0, SOFT, rows ? L"Back to the game" : L"Back");
}

static void draw_counter(int how)
{
    wchar_t s[96];
    const float ms = lbp_stats.frame_ms > 0.1f ? lbp_stats.frame_ms : 33.3f;
    memset(s_canvas.px, 0, (size_t)s_canvas.w * (size_t)s_canvas.h * 4);
    if (how == 2) swprintf(s, 96, L"%.0f fps   %.1f ms   work %.1f ms   worst %.0f ms",
                           1000.0f / ms, ms, lbp_stats.busy_ms, lbp_stats.worst_ms);
    else swprintf(s, 96, L"%.0f fps", 1000.0f / ms);
    box(0, 0, (float)s_canvas.w / s_scale - 1, (float)s_canvas.h / s_scale - 1, 9, (ink){ 0.05f, 0.045f, 0.04f, 0.72f });
    text((float)s_canvas.w / s_scale / 2, (float)s_canvas.h / s_scale / 2, 17, 1, 1, WHITE, s);
}

/* LBP_MENU_DUMP=<file.ppm>: the last menu drawn, for tests */
static void dump_canvas(void)
{
    static unsigned char line[3 * 7680];
    char part[1024];
    const char* path = getenv("LBP_MENU_DUMP");
    if (!path || !*path || s_canvas.w > 7680 || strlen(path) > sizeof part - 6) return;
    snprintf(part, sizeof part, "%s.part", path);   /* a reader never gets half a picture */
    FILE* f = fopen(part, "wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", s_canvas.w, s_canvas.h);
    for (int y = 0; y < s_canvas.h; y++) {
        const uint32_t* p = s_canvas.px + (size_t)y * s_canvas.w;
        for (int x = 0; x < s_canvas.w; x++) {
            line[3 * x] = (unsigned char)(p[x] >> 16);
            line[3 * x + 1] = (unsigned char)(p[x] >> 8);
            line[3 * x + 2] = (unsigned char)p[x];
        }
        fwrite(line, 3, (size_t)s_canvas.w, f);
    }
    fclose(f);
    remove(path);
    rename(part, path);
}

#ifndef LBP_PS5
static void put(int x, int y)
{
    POINT at = { x, y }, from = { 0, 0 };
    SIZE size = { s_canvas.w, s_canvas.h };
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(s_hwnd, NULL, &at, &size, s_canvas.dc, &from, 0, &bf, ULW_ALPHA);
}
#endif

/* ---- input -------------------------------------------------------------- */

#ifdef LBP_PS5
enum { K_UP = 1, K_DOWN = 2, K_LEFT = 4, K_RIGHT = 8, K_OK = 16, K_BACK = 32, K_PREV = 64, K_NEXT = 128,
       K_RESET = 256, K_MENU = 512, K_FIND = 1024 };
#else
static void click(int mx, int my)
{
    const float x = (float)mx / s_scale - panel_x(), y = (float)my / s_scale;
    if (x < 0 || x > PANEL_W || y < panel_y() || y > panel_y() + PANEL_H) { s_open = 0; return; }
    if (y > panel_y() + 60 && y < panel_y() + 106) {
        const int t = (int)floorf((x - 32) / ((PANEL_W - 64) / (float)TABS));
        if (t >= 0 && t < TABS) show_tab(t);
        return;
    }
    const int i = (int)floorf((y - rows_y()) / ROW_H) + s_top[s_tab];
    if (y < rows_y() || i >= s_top[s_tab] + SHOWN || i >= rows_here()) return;
    if (LEVELS) { if (s_at[s_tab] != i) move_to(i); else press_level(); return; }
    if (TROPHIES) { move_to(i); return; }
    const row* r = &k_tabs[s_tab].rows[i];
    if (s_at[s_tab] != i) move_to(i);
    if (r->kind == ROW_SLIDER || r->kind == ROW_BUTTON || r->kind == ROW_CHOICE) {
        if (x > PANEL_W - 110) change(r, 1, 0);
        else if (x > PANEL_W / 2) change(r, -1, 0);
    } else press(r);
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;   /* the game keeps the keyboard */
    if (m == WM_LBUTTONDOWN && s_open) {
        if (!s_kb) s_kb = 1;
        click((short)LOWORD(l), (short)HIWORD(l));
        s_redraw = 1;
        return 0;
    }
    if (m == WM_MOUSEWHEEL && s_open) {
        if (!s_kb) s_kb = 1;
        move_to(s_at[s_tab] + ((short)HIWORD(w) > 0 ? -1 : 1));
        s_redraw = 1;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static volatile LONG s_keys;   /* pressed in the game's window since the last look */
enum { K_UP = 1, K_DOWN = 2, K_LEFT = 4, K_RIGHT = 8, K_OK = 16, K_BACK = 32, K_PREV = 64, K_NEXT = 128,
       K_RESET = 256, K_MENU = 512, K_FIND = 1024 };

static int key_down(unsigned k)
{
    if (k == VK_F1 || (k == VK_ESCAPE && !s_open)) { s_kb = 1; s_redraw = 1; InterlockedOr(&s_keys, K_MENU); return 1; }
    if (!s_open) return 0;
    if (!s_kb) { s_kb = 1; s_redraw = 1; }
    if (LEVELS && ((k >= 'A' && k <= 'Z') || (k >= '0' && k <= '9') || k == VK_BACK || (k == VK_SPACE && s_search[0]))) {
        s_typed[s_typed_in & 15] = k == VK_BACK ? 8 : k >= 'A' && k <= 'Z' ? (LONG)k + 32 : (LONG)k;
        InterlockedIncrement(&s_typed_in);
        return 1;
    }
    const int bit = k == VK_UP || k == 'W' ? K_UP : k == VK_DOWN || k == 'S' ? K_DOWN
                  : k == VK_LEFT || k == 'A' ? K_LEFT : k == VK_RIGHT || k == 'D' ? K_RIGHT
                  : k == VK_RETURN || k == VK_SPACE ? K_OK : k == VK_ESCAPE ? K_BACK
                  : k == VK_PRIOR || k == 'Q' ? K_PREV : k == VK_NEXT || k == 'E' ? K_NEXT
                  : k == VK_DELETE ? K_RESET : 0;
    if (bit) InterlockedOr(&s_keys, bit);
    return bit != 0;
}

typedef DWORD (WINAPI *get_state)(DWORD, XINPUT_STATE*);
unsigned ps3_test_xbuttons(void);   /* cellPad.c: XPAD_FILE test presses */
int ps3_pad_sony_state(int n, XINPUT_STATE* out);   /* cellPad.c: a DualShock 4 / DualSense read from HID */
static int pad_keys(get_state get)
{
    static DWORD next_look[4];
    static int before, held;
    static ULONGLONG since;
    int now = 0;
    const DWORD t = GetTickCount();
    /* the four XInput slots, then up to four PlayStation pads that XInput can't see (#11) */
    for (DWORD i = 0; i < 8; i++) {
        XINPUT_STATE s;
        const unsigned fake = i == 0 ? ps3_test_xbuttons() : 0;   /* XPAD_FILE tests: a pad even if none is plugged in */
        if (i >= 4) { if (!ps3_pad_sony_state((int)i - 4, &s)) break; }
        else if (fake) memset(&s, 0, sizeof s);
        else if (next_look[i] && (int)(t - next_look[i]) < 0) continue;
        else if (!get || get(i, &s) != ERROR_SUCCESS) { next_look[i] = t + 1500; continue; }
        if (i < 4) next_look[i] = 0;
        const XINPUT_GAMEPAD* g = &s.Gamepad;
        const WORD b = (WORD)(g->wButtons | fake);
        if ((b & (XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_BACK)) == (XINPUT_GAMEPAD_START | XINPUT_GAMEPAD_BACK)) now |= K_MENU;
        if (!s_open) continue;
        if (s_kb && (b || g->sThumbLY > 18000 || g->sThumbLY < -18000 || g->sThumbLX > 18000 || g->sThumbLX < -18000)) {
            s_kb = 0; s_redraw = 1;   /* the pad again: its buttons in the hints */
        }
        if ((b & XINPUT_GAMEPAD_DPAD_UP) || g->sThumbLY > 18000) now |= K_UP;
        if ((b & XINPUT_GAMEPAD_DPAD_DOWN) || g->sThumbLY < -18000) now |= K_DOWN;
        if ((b & XINPUT_GAMEPAD_DPAD_LEFT) || g->sThumbLX < -18000) now |= K_LEFT;
        if ((b & XINPUT_GAMEPAD_DPAD_RIGHT) || g->sThumbLX > 18000) now |= K_RIGHT;
        if (b & XINPUT_GAMEPAD_A) now |= K_OK;
        if (b & XINPUT_GAMEPAD_B) now |= K_BACK;
        if (b & XINPUT_GAMEPAD_X) now |= K_RESET;
        if (b & XINPUT_GAMEPAD_Y) now |= K_FIND;
        if (b & XINPUT_GAMEPAD_LEFT_SHOULDER) now |= K_PREV;
        if (b & XINPUT_GAMEPAD_RIGHT_SHOULDER) now |= K_NEXT;
    }
    static int testing = -1;   /* XPAD_FILE tests drive the menu while the window is behind the terminal */
    if (testing < 0) testing = getenv("XPAD_FILE") != NULL;
    if (!lbp_game_has_focus() && !testing) { before = now; return 0; }
    int out = now & ~before;
    /* a direction held down repeats */
    const ULONGLONG ms = GetTickCount64();
    const int dir = now & (K_UP | K_DOWN | K_LEFT | K_RIGHT);
    if (dir != held) { held = dir; since = ms + 400; }
    else if (dir && ms >= since) { out |= dir; since = ms + 90; }
    before = now;
    return out;
}
#endif

static int act_on(int k)
{
    if (!k) return 0;
    if (k & K_MENU) { s_open = !s_open; s_spell = 0; s_note[0] = 0; s_quit_asked = 0; if (s_open) at_last_level(); return 1; }
    if (!s_open) return 0;
    if (LEVELS) {
        const int n = rows_here(), at = s_at[s_tab];
        if (s_spell) {
            if (k & (K_BACK | K_OK | K_FIND)) s_spell = 0;
            else if (k & (K_PREV | K_NEXT)) show_tab(s_tab + (k & K_NEXT ? 1 : -1));
            else if (k & (K_LEFT | K_RIGHT)) spell(0, k & K_RIGHT ? 1 : -1);
            else if (k & (K_UP | K_DOWN)) spell(k & K_DOWN ? 1 : -1, 0);
            return 1;
        }
        if (k & K_FIND) { s_spell = 1; if (!s_search[0]) spell(0, 1); return 1; }
        if (k & K_BACK) s_open = 0;
        else if (k & K_PREV) show_tab(s_tab - 1);
        else if (k & K_NEXT) show_tab(s_tab + 1);
        else if (k & K_UP) move_to(at - 1);
        else if (k & K_DOWN) move_to(at + 1);
        else if (k & K_LEFT) move_to(at > SHOWN ? at - SHOWN : 0);
        else if ((k & K_RIGHT) && n) move_to(at + SHOWN < n ? at + SHOWN : n - 1);
        else if (k & K_OK) press_level();
        else if ((k & K_RESET) && n) move_to((int)(((unsigned)rand() << 15 | (unsigned)rand()) % (unsigned)n));
        return 1;
    }
    if (TROPHIES) {
        if (k & K_BACK) s_open = 0;
        else if (k & K_PREV) show_tab(s_tab - 1);
        else if (k & K_NEXT) show_tab(s_tab + 1);
        else if (k & K_UP) move_to(s_at[s_tab] - 1);
        else if (k & K_DOWN) move_to(s_at[s_tab] + 1);
        return 1;
    }
    const row* r = &k_tabs[s_tab].rows[s_at[s_tab]];
    if (k & K_BACK) s_open = 0;
    else if (k & K_PREV) show_tab(s_tab - 1);
    else if (k & K_NEXT) show_tab(s_tab + 1);
    else if (k & K_UP) move_to(s_at[s_tab] - 1);
    else if (k & K_DOWN) move_to(s_at[s_tab] + 1);
    else if (k & K_LEFT) change(r, -1, 0);
    else if (k & K_RIGHT) change(r, 1, 0);
    else if (k & K_OK) press(r);
    else if ((k & K_RESET) && r->kind != ROW_ACTION)
        lbp_setting_set((lbp_setting_id)r->id, lbp_setting_default((lbp_setting_id)r->id));
    return 1;
}

/* LBP_MENU_SCRIPT="<seconds>:<key bits>,...": presses for tests */
static int script_keys(ULONGLONG start)
{
    static const char* at;
    static int read;
    double t;
    int bits, n;
    if (!read) { at = getenv("LBP_MENU_SCRIPT"); read = 1; }
    if (!at || sscanf(at, "%lf:%i%n", &t, &bits, &n) != 2) return 0;
    if ((double)(GetTickCount64() - start) / 1000.0 < t) return 0;
    at += n;
    if (*at == ',') at++;
    return bits;
}

/* ---- the thread --------------------------------------------------------- */

#ifdef LBP_PS5
#include "../../ps5/menu_ps5_run.inc"
#else
static void apply(void)
{
    static int said = -1;
    g_ps3_host_options.vsync = lbp_setting(LBP_VSYNC);
    g_ps3_host_options.stretch = lbp_setting(LBP_STRETCH);
    g_ps3_host_options.render_percent = lbp_setting(LBP_RESOLUTION);
    g_ps3_host_options.anisotropy = lbp_setting(LBP_TEXTURES);
    const int away = lbp_game_in_background();
    g_ps3_host_options.volume_percent =
        away && (lbp_setting(LBP_MUTE_UNFOCUSED) || lbp_setting(LBP_PAUSE_UNFOCUSED)) ? 0 : lbp_setting(LBP_VOLUME);
    g_ps3_host_options.rumble_percent = lbp_setting(LBP_RUMBLE);
    g_ps3_host_options.motion_sensitivity = lbp_setting(LBP_TILT);
    const int want = lbp_setting(LBP_FULLSCREEN), is = rsx_vulkan_window_fullscreen();
    static ULONGLONG asked;
    if (want != said) {
        said = want;
        asked = GetTickCount64();
        if (want != is) rsx_vulkan_window_set_fullscreen(want);
    } else if (is != want && GetTickCount64() - asked > 1000) {   /* F11 */
        lbp_setting_set(LBP_FULLSCREEN, is);
        said = is;
    }
}

static DWORD WINAPI menu_thread(LPVOID unused)
{
    (void)unused;
    const ULONGLONG start = GetTickCount64();
    srand((unsigned)start);
    const int test = getenv("LBP_MENU_SCRIPT") != NULL;
    while (!rsx_vulkan_window_handle()) Sleep(100);
    HMODULE xi = LoadLibraryExW(L"XInput1_4.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    get_state get = xi ? (get_state)(void (*)(void))GetProcAddress(xi, "XInputGetState") : NULL;
    WNDCLASSW wc = { .lpfnWndProc = proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"lbp_menu",
                     .hCursor = LoadCursor(NULL, IDC_ARROW) };
    RegisterClassW(&wc);
    s_hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT,
                             L"lbp_menu", L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL, wc.hInstance, NULL);
    if (!s_hwnd) return 1;
    int shown = 0, was_open = -1, was_w = 0, was_h = 0, was_x = 0, was_y = 0, was_how = -1;
    ULONGLONG counted = 0;
    const ULONGLONG settled = GetTickCount64() + 1000;
    for (;;) {
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        HWND game = (HWND)rsx_vulkan_window_handle();
        if (!game) return 0;
        if (GetTickCount64() > settled) apply();
        int redraw = act_on(pad_keys(get) | (int)InterlockedExchange(&s_keys, 0) | script_keys(start));
        if (InterlockedExchange(&s_redraw, 0)) redraw = 1;
        if (type_search() | levels_news()) redraw = 1;
        static int was_level; static ULONGLONG said_at;
        const int level = lbp_level_state(NULL, 0);
        if (level != was_level || (level == LBP_LV_GETTING && GetTickCount64() - said_at > 250)) {
            was_level = level; said_at = GetTickCount64(); redraw = 1;
        }
        RECT c;
        POINT o = { 0, 0 };
        GetClientRect(game, &c);
        ClientToScreen(game, &o);
        static ULONGLONG polled;
        if (GetTickCount64() - polled > 1000) { polled = GetTickCount64(); lbp_trophies_poll(); }
        const wchar_t* toast = lbp_trophy_toast();
        static int had_toast;
        if (!!toast != had_toast) { had_toast = !!toast; redraw = 1; }
        const int how = toast ? 3 : lbp_setting(LBP_SHOW_FPS), open = (int)s_open;
        const int visible = (open || how) && c.bottom > 100 && !IsIconic(game) && (lbp_game_has_focus() || test);
        if (!visible) {
            if (shown) { ShowWindow(s_hwnd, SW_HIDE); shown = 0; }
            MsgWaitForMultipleObjects(0, NULL, FALSE, open ? 15 : 40, QS_ALLINPUT);
            continue;
        }
        if (open != was_open) {
            /* clicks reach the game except while the menu is up */
            const LONG_PTR ex = GetWindowLongPtrW(s_hwnd, GWL_EXSTYLE);
            SetWindowLongPtrW(s_hwnd, GWL_EXSTYLE, open ? ex & ~(LONG_PTR)WS_EX_TRANSPARENT : ex | WS_EX_TRANSPARENT);
        }
        if (open != was_open || c.right != was_w || c.bottom != was_h || o.x != was_x || o.y != was_y ||
            how != was_how || !shown) redraw = 1;
        if (!open && GetTickCount64() - counted >= 500) redraw = 1;
        if (redraw) {
            s_scale = (float)c.bottom / 720.0f;
            if (s_scale * (PANEL_W + 40) > (float)c.right) s_scale = (float)c.right / (PANEL_W + 40);
            if (open) {
                if (resize(&s_canvas, c.right, c.bottom)) { draw_menu(); put(o.x, o.y); dump_canvas(); }
            } else {
                const int m = (int)(12 * s_scale);
                counted = GetTickCount64();
                if (how == 3 && resize(&s_canvas, (int)(460 * s_scale), (int)(44 * s_scale))) {
                    draw_toast(toast);
                    put(o.x + m, o.y + m);
                } else if (how != 3 && resize(&s_canvas, (int)((how == 2 ? 430 : 96) * s_scale), (int)(32 * s_scale))) {
                    draw_counter(how);
                    put(o.x + m, o.y + m);
                }
            }
            was_open = open; was_how = how;
            was_w = c.right; was_h = c.bottom; was_x = o.x; was_y = o.y;
        }
        if (!shown) { ShowWindow(s_hwnd, SW_SHOWNOACTIVATE); shown = 1; }
        MsgWaitForMultipleObjects(0, NULL, FALSE, open ? 12 : 40, QS_ALLINPUT);
    }
}

__attribute__((constructor)) static void lbp_menu_start(void)
{
    lbp_controls_install();
    lbp_voices_install();
    if (lbp_setting(LBP_FULLSCREEN)) _putenv_s("PS3RECOMP_FULLSCREEN", "1");   /* full screen from the first picture */
    g_ps3_host_options.key_down = key_down;
#ifdef LBP_V130
    lbp_unlock_at_start();      /* before the game reads the profile */
#endif
    lbp_level_at_start();       /* before the game, or the line below, opens anything */
    if (!lbp_level_playing()) lbp_save_at_start();
    CreateThread(NULL, 0, menu_thread, NULL, 0, NULL);
}
#endif
#else
int lbp_menu_open(void) { return 0; }
int lbp_game_has_focus(void) { return 1; }
int lbp_game_in_background(void) { return 0; }
#endif
