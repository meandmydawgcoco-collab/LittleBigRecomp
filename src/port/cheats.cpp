/* What the menu changes inside the game (BCES00141 02.00): cheats, the sound
 * groups, and switches the game's makers left in it. Called from the lifted
 * code where tools/relift.py put a hook, always on the game's own thread. */
#include "ppu_recomp.h"
#include "hooks.h"
#include "settings.h"
#include "ps3emu/host_options.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#include <dbghelp.h>
#endif

extern "C" void ps3_indirect_call(ppu_context* ctx);
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);

static const uint32_t ALL_LEVELS   = 0x009BAF48;   /* "AllowAllDeveloperLevels" */
static const uint32_t HIDE_HUD     = 0x00874A00;   /* the names the switches are asked for by */
static const uint32_t SKIP_INTRO   = 0x00859948;
static const uint32_t SOUND_GROUPS = 0x00A121E0 + 0x76C;   /* FMOD's "master" event category */

/* a character's own fields; 1.30 put 0x1A0 more in front of them */
#ifdef LBP_V130
static const uint32_t C_SPEED = 0x928, C_JUMP = 0x92C, C_STATE = 0x934, C_BY = 0x950;
#else
static const uint32_t C_SPEED = 0x788, C_JUMP = 0x78C, C_STATE = 0x794, C_BY = 0x7B0;
#endif

/* A character's body (+0xC of its thing): speed at +0x20, +0x24, place at +0x30, +0x34. */
static const float FLY_SPEED = 20.0f;   /* about a quick run, upwards */

static bool s_log = getenv("LBP_CHEAT_LOG") != nullptr;


/* A part of a character. The player's own thing has a player part at +0x24. */
static bool is_player(uint32_t creature)
{
    const uint32_t thing = vm_read32(creature + 0x8);
    return thing && vm_read32(thing + 0x24);
}

/* every character, every frame, before it looks at what it touches */
extern "C" double lbp_now_ms(void);
extern "C" void lbp_bot_seen(uint32_t body, uint32_t state, uint32_t thing);   /* bot.cpp: the test player */
extern "C" void lbp_bot_frame(void);

extern "C" void lbp_creature(ppu_context* ctx)
{
    const uint32_t c = (uint32_t)ctx->gpr[3];
    if (!is_player(c)) return;
    { const uint32_t bd = vm_read32(vm_read32(c + 0x8) + 0xC); if (bd) lbp_bot_seen(bd, vm_read32(c + C_STATE), vm_read32(c + 0x8)); }
    { static int off = -1; if (off < 0) off = getenv("LBP_NO_CREATURE") != nullptr; if (off) return; }
    const uint32_t body = vm_read32(vm_read32(c + 0x8) + 0xC);
    if (body && lbp_setting(LBP_FLY) && (g_ps3_host_options.pad_buttons & 0x4000) && !vm_read32(c + C_STATE) &&
        lbp_guest_float(body + 0x24) < FLY_SPEED)
        lbp_set_guest_float(body + 0x24, FLY_SPEED);
#ifndef LBP_V130   /* 1.30 undoes it: not in its menu */
    /* no-clip: the place is set from the left stick each frame and the speed
     * held at nothing, so neither falling nor a wall can move you */
    static bool noclip_was_on;
    if (!(body && lbp_setting(LBP_NOCLIP))) noclip_was_on = false;
    else {
        static const float NOCLIP_SPEED = 30.0f;   /* a little over a run, per frame */
        const float sx = ((float)g_ps3_host_options.pad_lx - 128.0f) / 128.0f;
        const float sy = (128.0f - (float)g_ps3_host_options.pad_ly) / 128.0f;
        static uint32_t held_body;
        static float hx, hy;
        if (!noclip_was_on || held_body != body) { noclip_was_on = true; held_body = body; hx = lbp_guest_float(body + 0x30); hy = lbp_guest_float(body + 0x34); }
        if (sx > 0.15f || sx < -0.15f) hx += sx * NOCLIP_SPEED;
        if (sy > 0.15f || sy < -0.15f) hy += sy * NOCLIP_SPEED;
        lbp_set_guest_float(body + 0x30, hx);
        lbp_set_guest_float(body + 0x34, hy);
        lbp_set_guest_float(body + 0x20, 0.0f);
        lbp_set_guest_float(body + 0x24, 0.0f);
    }
#endif
    const int jump = lbp_setting(LBP_JUMP), speed = lbp_setting(LBP_WALK_SPEED);
    if (s_log) {
        static int n;
        static const bool every = getenv("LBP_MOVE_LOG") != nullptr;
        if (every)                           /* for checking the game's speed against the clock */
            fprintf(stderr, "[move] %.2f %.2f %.2f %.2f %.2f\n", lbp_now_ms(), lbp_guest_float(body + 0x30),
                    lbp_guest_float(body + 0x34), lbp_guest_float(body + 0x20), lbp_guest_float(body + 0x24));
        if (n++ % 30 == 0)
            fprintf(stderr, "[cheat] player %08X at %.0f,%.0f going %.0f,%.0f state %u speed %.2f jump %.2f touched %u\n", c,
                    lbp_guest_float(body + 0x30), lbp_guest_float(body + 0x34), lbp_guest_float(body + 0x20),
                    lbp_guest_float(body + 0x24), vm_read32(c + C_STATE),
                    lbp_guest_float(c + C_SPEED), lbp_guest_float(c + C_JUMP), vm_read32(c + C_BY));
    }
    /* written only when they differ: 1.30 keeps them, so off has to put back 1 */
    const float want_speed = (float)speed / 100.0f, want_jump = (float)jump / 100.0f;
    if (lbp_guest_float(c + C_SPEED) != want_speed) lbp_set_guest_float(c + C_SPEED, want_speed);
    if (lbp_guest_float(c + C_JUMP) != want_jump) lbp_set_guest_float(c + C_JUMP, want_jump);
}

/* a character is about to change state: 2 is hurt, 3 is dying. What did it is at
 * +0x7B0, 0 for leaving by the Popit, which has to keep working. */
extern "C" int lbp_refuse_state(ppu_context* ctx)
{
    const uint32_t c = (uint32_t)ctx->gpr[3], state = (uint32_t)ctx->gpr[4];
    const bool player = is_player(c);
    const uint32_t by = vm_read32(c + C_BY);
    const int refuse = player && (state == 2 || state == 3) && by && lbp_setting(LBP_INVINCIBLE);
    if (s_log && player && vm_read32(c + C_STATE) != state) {
        static int n;
        if (n++ < 400) fprintf(stderr, "[cheat] player state %u -> %u by %u%s\n", vm_read32(c + C_STATE), state, by, refuse ? ", refused" : "");
    }
    return refuse;
}

/* the checkpoint in use, 0 for none: +0x14 the lives it has left, +0x18 what it started with */
extern "C" void lbp_checkpoint(ppu_context* ctx)
{
    const uint32_t p = (uint32_t)ctx->gpr[3];
    if (!p) return;
    const int32_t left = (int32_t)vm_read32(p + 0x14), most = (int32_t)vm_read32(p + 0x18);
    if (s_log) {
        static int32_t was = -99;
        if (left != was) fprintf(stderr, "[cheat] checkpoint %08X lives %d of %d\n", p, left, most);
        was = left;
    }
    if (lbp_setting(LBP_LIVES) && left >= 0 && left < most) vm_write32(p + 0x14, (uint32_t)most);
}

/* a vector register's four floats, kept as the PS3 has them: big-endian, in order */
static float vget(ppu_context* ctx, int v, int i)
{
    const uint8_t* b = (const uint8_t*)&ctx->vr[v] + 4 * i;
    const uint32_t u = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
    float f;
    memcpy(&f, &u, 4);
    return f;
}
static void vset(ppu_context* ctx, int v, int i, float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    uint8_t* b = (uint8_t*)&ctx->vr[v] + 4 * i;
    b[0] = (uint8_t)(u >> 24); b[1] = (uint8_t)(u >> 16); b[2] = (uint8_t)(u >> 8); b[3] = (uint8_t)u;
}

/* a script sets the view (SetCameraFromTo): vr2 the eye, vr3 what it looks at */
extern "C" void lbp_camera(ppu_context* ctx)
{
    if (s_log) fprintf(stderr, "[camera] set by a script: eye %.0f %.0f %.0f\n", vget(ctx, 2, 0), vget(ctx, 2, 1), vget(ctx, 2, 2));
}

/* a look-at matrix is made: which callers make the view (LBP_CHEAT_LOG) */
#ifdef LBP_V130
static const uint32_t GAME_CAMERA = 0x00170A34;   /* where the game's own camera makes its view */
#else
static const uint32_t GAME_CAMERA = 0x00215978;   /* the same place in 1.01 */
#endif

/* "Free camera": the game's view moved by an offset the right stick and L2/R2 change */
static void free_camera(ppu_context* ctx)
{
    static float off[3];
    static double last;
    if (!lbp_setting(LBP_FREE_CAMERA)) { off[0] = off[1] = off[2] = 0.0f; return; }
    const double now = lbp_now_ms();
    if (now - last > 25.0) {   /* once a frame */
        last = now;
        const float sx = ((float)g_ps3_host_options.pad_rx - 128.0f) / 128.0f;
        const float sy = (128.0f - (float)g_ps3_host_options.pad_ry) / 128.0f;
        const uint32_t b = g_ps3_host_options.pad_buttons;
        if (sx > 0.15f || sx < -0.15f) off[0] += sx * 40.0f;
        if (sy > 0.15f || sy < -0.15f) off[1] += sy * 40.0f;
        if (b & 0x0100) off[2] += 40.0f;   /* L2: back */
        if ((b & 0x0200) && off[2] > -4000.0f) off[2] -= 40.0f;   /* R2: in */
    }
    for (int i = 0; i < 2; i++) { vset(ctx, 2, i, vget(ctx, 2, i) + off[i]); vset(ctx, 3, i, vget(ctx, 3, i) + off[i]); }
    vset(ctx, 2, 2, vget(ctx, 2, 2) + off[2]);
}

/* The level limits (RLimitsSettings): +0x50 the fraction the thermometer warns at,
 * then 33 whole-number limits. +0x54 to +0xA0 are counts (stickers, shapes,
 * things, joints, switches, mesh vertices); +0xA4 on are memory and profile
 * sizes, which the PS3's real memory pools stand behind and stay as they are. */
static const uint32_t LIM_FIRST = 0x54, LIM_COUNTS_END = 0xA4, LIM_SCALE = 4;
static uint32_t s_limits, s_limits_new;

extern "C" void lbp_limits(ppu_context* ctx)
{
    s_limits = (uint32_t)ctx->gpr[4];
    s_limits_new = 1;   /* read the game's own values on the next frame, once filled in */
}

static void bigger_thermometer(void)
{
    static uint32_t orig[(LIM_COUNTS_END - LIM_FIRST) / 4], at;
    if (!s_limits) return;
    if (s_limits_new || at != s_limits) {
        if (!vm_read32(s_limits + 0x90)) return;   /* not loaded yet */
        for (uint32_t i = 0; i < (LIM_COUNTS_END - LIM_FIRST) / 4; i++) orig[i] = vm_read32(s_limits + LIM_FIRST + 4 * i);
        if (s_log) fprintf(stderr, "[limits] at %08X: things %u shapes %u stickers %u switches %u, warn at %.2f\n", s_limits,
                           vm_read32(s_limits + 0x90), vm_read32(s_limits + 0x88), vm_read32(s_limits + 0x78), vm_read32(s_limits + 0x9C),
                           lbp_guest_float(s_limits + 0x50));
        s_limits_new = 0;
        at = s_limits;
        if (getenv("LBP_RE_SCAN")) {   /* research: which globals point at the record, or just before it */
            for (uint32_t g = 0x00800000u; g < 0x00C00000u; g += 4) {
                const uint32_t v = vm_read32(g);
                if (v >= s_limits - 0x100 && v <= s_limits) fprintf(stderr, "[re] global %08X -> record%+d\n", g, (int)(v - s_limits));
            }
        }
    }
    const uint32_t k = lbp_setting(LBP_UNLIMITED_THERMO) ? LIM_SCALE : 1;
    for (uint32_t i = 0; i < (LIM_COUNTS_END - LIM_FIRST) / 4; i++) {
        const uint32_t want = orig[i] * k, a = s_limits + LIM_FIRST + 4 * i;
        if (vm_read32(a) != want) vm_write32(a, want);
    }
    static uint32_t told;
    if (s_log && told != vm_read32(s_limits + 0x90)) {
        told = vm_read32(s_limits + 0x90);
        fprintf(stderr, "[limits] now things %u shapes %u stickers %u switches %u\n", told, vm_read32(s_limits + 0x88),
                vm_read32(s_limits + 0x78), vm_read32(s_limits + 0x9C));
    }
}

/* research (LBP_RE_GUARD): the page holding the limits is made unreadable, and
 * each piece of code that reads a limit is noted, with the field it read. */
#ifdef _WIN32
static uint8_t* s_guard_page;
static uint32_t s_guard_lo, s_guard_hi;
static volatile LONG s_guard_n;
static struct { DWORD64 rip; uint32_t field; } s_guard_hit[64];
static __declspec(thread) int t_stepping;
static LONG CALLBACK guard_handler(EXCEPTION_POINTERS* e)
{
    const DWORD code = e->ExceptionRecord->ExceptionCode;
    if (code == EXCEPTION_ACCESS_VIOLATION && s_guard_page) {
        uint8_t* at = (uint8_t*)e->ExceptionRecord->ExceptionInformation[1];
        if (at < s_guard_page || at >= s_guard_page + 4096) return EXCEPTION_CONTINUE_SEARCH;
        const uint32_t guest = (uint32_t)(at - vm_base);
        if (guest >= s_guard_lo && guest < s_guard_hi) {
            const DWORD64 rip = e->ContextRecord->Rip;
            bool seen = false;
            for (LONG i = 0; i < s_guard_n; i++) if (s_guard_hit[i].rip == rip) seen = true;
            if (!seen && s_guard_n < 64) { const LONG i = InterlockedIncrement(&s_guard_n) - 1; s_guard_hit[i].rip = rip; s_guard_hit[i].field = guest - s_limits; }
        }
        DWORD old;
        VirtualProtect(s_guard_page, 4096, PAGE_READWRITE, &old);
        e->ContextRecord->EFlags |= 0x100;   /* one instruction, then guard again */
        t_stepping = 1;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (code == EXCEPTION_SINGLE_STEP && t_stepping) {
        t_stepping = 0;
        DWORD old;
        VirtualProtect(s_guard_page, 4096, PAGE_NOACCESS, &old);
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
static void guard_arm(void)
{
    static int on = -1;
    if (on < 0) on = getenv("LBP_RE_GUARD") != nullptr;
    if (!on || s_guard_page || !s_limits) return;
    s_guard_lo = s_limits + 0x50;
    s_guard_hi = s_limits + 0xD8;
    AddVectoredExceptionHandler(1, guard_handler);
    s_guard_page = (uint8_t*)((uintptr_t)(vm_base + s_limits + 0x50) & ~(uintptr_t)4095);
    DWORD old;
    VirtualProtect(s_guard_page, 4096, PAGE_NOACCESS, &old);
    fprintf(stderr, "[re] guarding the limits at %08X\n", s_limits);
}
static void guard_report(void)
{
    static LONG told;
    if (!s_guard_page || told == s_guard_n) return;
    static bool sym;
    if (!sym) { sym = true; SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS); SymInitialize(GetCurrentProcess(), NULL, TRUE); }
    for (; told < s_guard_n; told++) {
        char b[sizeof(SYMBOL_INFO) + 256]; SYMBOL_INFO* y = (SYMBOL_INFO*)b;
        y->SizeOfStruct = sizeof *y; y->MaxNameLen = 255; DWORD64 d = 0;
        const char* n = SymFromAddr(GetCurrentProcess(), s_guard_hit[told].rip, &d, y) ? y->Name : "?";
        fprintf(stderr, "[re] limit +0x%X read by %s+0x%llX\n", s_guard_hit[told].field, n, (unsigned long long)d);
    }
}
#else
static void guard_arm(void) {}
static void guard_report(void) {}
#endif

/* research (LBP_RE_SCAN): the undo history's root, 1.01 only */
static void undo_watch(void)
{
#ifndef LBP_V130
    static int on = -1;
    if (on < 0) on = getenv("LBP_RE_SCAN") != nullptr;
    if (!on) return;
    static uint32_t last[8];
    uint32_t w[8];
    for (int i = 0; i < 8; i++) w[i] = vm_read32(0x00A23340u + 4 * i);
    if (memcmp(w, last, sizeof w)) {
        memcpy(last, w, sizeof w);
        int n = 0;   /* walk the list from +0x4 by each node's first word */
        for (uint32_t p = w[1]; p && n < 100000; n++) { p = vm_read32(p); if (p == w[1]) break; }
        fprintf(stderr, "[re] undo root %08X %08X %08X %08X %08X %08X %08X %08X, %d nodes\n",
                w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], n);
    }
#endif
}

extern "C" void lbp_lookat(ppu_context* ctx)
{
    if ((uint32_t)ctx->lr == GAME_CAMERA) { undo_watch(); guard_arm(); guard_report(); }
    if (GAME_CAMERA && (uint32_t)ctx->lr == GAME_CAMERA) { free_camera(ctx); bigger_thermometer(); lbp_bot_frame(); }
    if (!s_log) return;
    static uint32_t lr[16], n[16];
    static int calls;
    const uint32_t at = (uint32_t)ctx->lr;
    for (int i = 0; i < 16; i++) {
        if (lr[i] == at) { n[i]++; break; }
        if (!lr[i]) { lr[i] = at; n[i] = 1;
            fprintf(stderr, "[lookat] new caller %08X out %08X cam %08X eye %.0f %.0f %.0f at %.0f %.0f %.0f\n", at,
                    (uint32_t)ctx->gpr[3], vm_read32(0x00917B10u), vget(ctx, 2, 0), vget(ctx, 2, 1), vget(ctx, 2, 2),
                    vget(ctx, 3, 0), vget(ctx, 3, 1), vget(ctx, 3, 2));
            break; }
    }
    if (++calls % 600 == 0) {
        for (int i = 0; i < 16 && lr[i]; i++) fprintf(stderr, "[lookat] %08X x%u\n", lr[i], n[i]);
        fprintf(stderr, "[lookat] eye %.0f %.0f %.0f from %08X\n", vget(ctx, 2, 0), vget(ctx, 2, 1), vget(ctx, 2, 2), at);
    }
}

/* 1.30: a checkpoint's lives were just read into r9; 0 is the game's own "no limit" */
extern "C" void lbp_lives_130(ppu_context* ctx)
{
    if (s_log) {
        static uint32_t was = 0xFFFFFFFFu;
        if ((uint32_t)ctx->gpr[9] != was) fprintf(stderr, "[cheat] lives read %d\n", (int)(int32_t)ctx->gpr[9]);
        was = (uint32_t)ctx->gpr[9];
    }
    if (lbp_setting(LBP_LIVES)) ctx->gpr[9] = 0;
}

/* the game asks whether one of its makers' switches is on: r4 is the name */
extern "C" int lbp_switch(ppu_context* ctx)
{
    const uint32_t name = (uint32_t)ctx->gpr[4];
    if (name == HIDE_HUD && lbp_setting(LBP_HIDE_HUD)) { ctx->gpr[3] = 1; return 1; }
    /* asked once for the films; the other time it means something else */
    if (name == SKIP_INTRO && ctx->lr == 0x00022A14 && lbp_setting(LBP_SKIP_FILMS)) { ctx->gpr[3] = 1; return 1; }
    return 0;
}

/* calls entry `slot` of a game object's table of functions: r4 and r5 are the arguments */
static uint32_t call_method(ppu_context* ctx, uint32_t object, int slot, uint32_t r4, uint32_t r5)
{
    const uint32_t desc = vm_read32(vm_read32(object) + 4 * slot);
    const ppu_context saved = *ctx;
    ctx->gpr[1] -= 0x400;
    ctx->gpr[3] = object;
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->ctr = vm_read32(desc);
    ctx->gpr[2] = vm_read32(desc + 4);
    ps3_indirect_call(ctx);
    while (g_trampoline_fn) {   /* a piece of a split function carries on here */
        void (*next)(void*) = g_trampoline_fn;
        g_trampoline_fn = nullptr;
        next(ctx);
    }
    const uint32_t result = (uint32_t)ctx->gpr[3];
    *ctx = saved;
    return result;
}

/* The sound groups a slider stands for. The game fades them itself, for a film
 * or the narrator, so a slider takes its part of whatever volume it picks. */
static const struct { const char* name; lbp_setting_id id; } k_sliders[] = {
    { "music", LBP_MUSIC }, { "sfx", LBP_EFFECTS }, { "UI", LBP_EFFECTS }, { "ambience", LBP_AMBIENCE },
    { "VO", LBP_VOICES }, { "gibberish_speech", LBP_VOICES }, { "tutorial_video", LBP_VOICES }, { "voip", LBP_VOICES },
};
static const int SLIDERS = sizeof k_sliders / sizeof *k_sliders;
static uint32_t s_channels[SLIDERS];

static float slider(int i)
{
    const float v = (float)lbp_setting(k_sliders[i].id) / 100.0f;
    return v * v;   /* steps the ear hears as even */
}

/* the game's mixer is about to set a channel group (r3) to a volume (f1) */
extern "C" void lbp_mixer_volume(ppu_context* ctx)
{
    for (int i = 0; i < SLIDERS; i++)
        if (s_channels[i] && s_channels[i] == (uint32_t)ctx->gpr[3]) ctx->fpr[1] *= slider(i);
}

/* Finds the groups again about twice a second, loading a level can make new ones,
 * and sets those the mixer leaves alone. */
static void sound_groups(ppu_context* ctx)
{
    static int wait;
    static float last[SLIDERS];
    static uint32_t of[SLIDERS];
    const uint32_t master = vm_read32(SOUND_GROUPS);
    if (!master) return;
    if (--wait < 0) {
        const uint32_t out = (uint32_t)ctx->gpr[1] - 0x100;
        wait = 30;
        for (int i = 0; i < SLIDERS; i++) s_channels[i] = 0;
        for (uint32_t n = 0; n < 32; n++) {
            vm_write32(out, 0);
            if (call_method(ctx, master, 2, n, out) || !vm_read32(out)) break;   /* getCategoryByIndex */
            const uint32_t group = vm_read32(out);
            if (call_method(ctx, group, 0, out, out + 4) || !vm_read32(out + 4)) continue;   /* getInfo */
            const char* name = (const char*)vm_base + vm_read32(out + 4);
            for (int i = 0; i < SLIDERS; i++)
                if (!strcmp(name, k_sliders[i].name)) {
                    if (of[i] != group) last[i] = 1.0f;
                    of[i] = group;
                    s_channels[i] = vm_read32(group + 0x4C);
                }
        }
    }
    for (int i = 0; i < SLIDERS; i++) {
        if (!s_channels[i] || last[i] == slider(i)) continue;
        last[i] = slider(i);
        ctx->fpr[1] = last[i];
        call_method(ctx, of[i], 7, 0, 0);   /* setVolume */
        if (s_log) fprintf(stderr, "[cheat] %s to %.2f\n", k_sliders[i].name, last[i]);
    }
}

/* at the end of every frame */
extern "C" void lbp_game_settings(ppu_context* ctx)
{
#ifndef LBP_V130   /* 1.01's addresses; 1.30 has no such switch, and its sound groups aren't found yet */
    vm_write8(ALL_LEVELS, (uint8_t)lbp_setting(LBP_ALL_LEVELS));
    const double f1 = ctx->fpr[1];   /* the caller is in the middle of a function */
    sound_groups(ctx);
    ctx->fpr[1] = f1;
#else
    (void)ctx;
#endif
}
