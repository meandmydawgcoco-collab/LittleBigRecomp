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

extern "C" void ps3_indirect_call(ppu_context* ctx);
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);

static const uint32_t ALL_LEVELS   = 0x009BAF48;   /* "AllowAllDeveloperLevels" */
static const uint32_t HIDE_HUD     = 0x00874A00;   /* the names the switches are asked for by */
static const uint32_t SKIP_INTRO   = 0x00859948;
static const uint32_t SOUND_GROUPS = 0x00A121E0 + 0x76C;   /* FMOD's "master" event category */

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

extern "C" void lbp_creature(ppu_context* ctx)
{
    static bool changed;
    const uint32_t c = (uint32_t)ctx->gpr[3];
    if (!is_player(c)) return;
    const uint32_t body = vm_read32(vm_read32(c + 0x8) + 0xC);
    if (body && lbp_setting(LBP_FLY) && (g_ps3_host_options.pad_buttons & 0x4000) && !vm_read32(c + 0x794) &&
        lbp_guest_float(body + 0x24) < FLY_SPEED)
        lbp_set_guest_float(body + 0x24, FLY_SPEED);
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
                    lbp_guest_float(body + 0x24), vm_read32(c + 0x794),
                    lbp_guest_float(c + 0x788), lbp_guest_float(c + 0x78C), vm_read32(c + 0x7B0));
    }
    if (jump == 100 && speed == 100 && !changed) return;
    lbp_set_guest_float(c + 0x788, (float)speed / 100.0f);
    lbp_set_guest_float(c + 0x78C, (float)jump / 100.0f);
    changed = jump != 100 || speed != 100;
}

/* a character is about to change state: 2 is hurt, 3 is dying. What did it is at
 * +0x7B0, 0 for leaving by the Popit, which has to keep working. */
extern "C" int lbp_refuse_state(ppu_context* ctx)
{
    const uint32_t c = (uint32_t)ctx->gpr[3], state = (uint32_t)ctx->gpr[4];
    const bool player = is_player(c);
    const uint32_t by = vm_read32(c + 0x7B0);
    const int refuse = player && (state == 2 || state == 3) && by && lbp_setting(LBP_INVINCIBLE);
    if (s_log && player && vm_read32(c + 0x794) != state) {
        static int n;
        if (n++ < 400) fprintf(stderr, "[cheat] player state %u -> %u by %u%s\n", vm_read32(c + 0x794), state, by, refuse ? ", refused" : "");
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
    vm_write8(ALL_LEVELS, (uint8_t)lbp_setting(LBP_ALL_LEVELS));
    const double f1 = ctx->fpr[1];   /* the caller is in the middle of a function */
    sound_groups(ctx);
    ctx->fpr[1] = f1;
}
