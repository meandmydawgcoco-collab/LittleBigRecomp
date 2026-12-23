/* settings.ini: one "name = value" line per setting, next to where the game is
 * started. A line that is missing or makes no sense leaves the default; an
 * environment variable LBP_<NAME> wins over the file for one run. */
#include "settings.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct { const char* name; int def, min, max; } k_set[LBP_SETTING_COUNT] = {
    [LBP_FULLSCREEN]    = { "fullscreen", 1, 0, 1 },
    [LBP_FPS_LIMIT]     = { "fps_limit", 30, 0, 144 },
    [LBP_VSYNC]         = { "vsync", 1, 0, 1 },
    [LBP_STRETCH]       = { "stretch", 0, 0, 1 },
    [LBP_RESOLUTION]    = { "resolution", 150, 50, 300 },
    [LBP_TEXTURES]      = { "texture_filter", 16, 0, 16 },
    [LBP_SHOW_FPS]      = { "show_fps", 0, 0, 2 },
    [LBP_VOLUME]        = { "volume", 100, 0, 100 },
    [LBP_MUSIC]         = { "music", 100, 0, 100 },
    [LBP_EFFECTS]       = { "effects", 100, 0, 100 },
    [LBP_AMBIENCE]      = { "ambience", 100, 0, 100 },
    [LBP_VOICES]        = { "voices", 100, 0, 100 },
    [LBP_RUMBLE]        = { "rumble", 100, 0, 100 },
    [LBP_TILT]          = { "head_tilt", 100, 0, 200 },
    [LBP_DEADZONE_L]    = { "deadzone_left", 20, 0, 60 },
    [LBP_DEADZONE_R]    = { "deadzone_right", 20, 0, 60 },
    [LBP_STICK_SPEED]   = { "stick_speed", 100, 50, 200 },
    [LBP_SWAP_STICKS]   = { "swap_sticks", 0, 0, 1 },
    [LBP_BIND_CROSS]    = { "button_cross", 0, 0, 12 },
    [LBP_BIND_CIRCLE]   = { "button_circle", 1, 0, 12 },
    [LBP_BIND_SQUARE]   = { "button_square", 2, 0, 12 },
    [LBP_BIND_TRIANGLE] = { "button_triangle", 3, 0, 12 },
    [LBP_BIND_L1]       = { "button_l1", 4, 0, 12 },
    [LBP_BIND_R1]       = { "button_r1", 5, 0, 12 },
    [LBP_BIND_L2]       = { "button_l2", 6, 0, 12 },
    [LBP_BIND_R2]       = { "button_r2", 7, 0, 12 },
    [LBP_BIND_L3]       = { "button_l3", 8, 0, 12 },
    [LBP_BIND_R3]       = { "button_r3", 9, 0, 12 },
    [LBP_BIND_START]    = { "button_start", 10, 0, 12 },
    [LBP_BIND_SELECT]   = { "button_select", 11, 0, 12 },
    [LBP_GAME_SPEED]    = { "game_speed", 100, 25, 200 },
    [LBP_JUMP]          = { "jump", 100, 50, 300 },
    [LBP_WALK_SPEED]    = { "walk_speed", 100, 50, 300 },
    [LBP_FLY]           = { "fly", 0, 0, 1 },
    [LBP_SKIP_FILMS]    = { "skip_films", 0, 0, 1 },
    [LBP_LIVES]         = { "infinite_lives", 0, 0, 1 },
    [LBP_INVINCIBLE]    = { "invincible", 0, 0, 1 },
    [LBP_ALL_LEVELS]    = { "all_levels", 0, 0, 1 },
    [LBP_HIDE_HUD]      = { "hide_hud", 0, 0, 1 },
    [LBP_NOCLIP]        = { "noclip", 0, 0, 1 },
    [LBP_FREE_CAMERA]   = { "free_camera", 0, 0, 1 },
    [LBP_PAUSE_UNFOCUSED] = { "pause_in_background", 0, 0, 1 },
    [LBP_MUTE_UNFOCUSED]  = { "mute_in_background", 0, 0, 1 },
    [LBP_TROPHY_POPUP]    = { "trophy_popup", 1, 0, 1 },
    [LBP_UNLIMITED_THERMO] = { "unlimited_thermo", 0, 0, 1 },
    [LBP_UNLOCK_ALL]       = { "unlock_all", 0, 0, 1 },
    [LBP_NO_BUBBLE_FX]     = { "no_bubble_fx", 0, 0, 1 },
    [LBP_NO_BLUR]          = { "no_blur", 0, 0, 1 },
    [LBP_PAUSE_IN_MENU]    = { "pause_in_menu", 1, 0, 1 },
    [LBP_VOICE_LANGUAGE]   = { "voice_language", 0, 0, 14 },
};
static volatile int s_value[LBP_SETTING_COUNT];
static int s_ready;

static const char* path(void)
{
    const char* p = getenv("LBP_SETTINGS");
    return p && *p ? p : "settings.ini";
}

static void store(int id, int v)
{
    if (v < k_set[id].min) v = k_set[id].min;
    if (v > k_set[id].max) v = k_set[id].max;
    s_value[id] = v;
}

static void load(void)
{
    for (int i = 0; i < LBP_SETTING_COUNT; i++) s_value[i] = k_set[i].def;
    FILE* f = fopen(path(), "r");
    if (f) {
        char line[256], name[64];
        int v;
        while (fgets(line, sizeof line, f))
            if (sscanf(line, " %63[a-z0-9_] = %d", name, &v) == 2)
                for (int i = 0; i < LBP_SETTING_COUNT; i++)
                    if (!strcmp(name, k_set[i].name)) store(i, v);
        fclose(f);
    }
    for (int i = 0; i < LBP_SETTING_COUNT; i++) {
        char var[80] = "LBP_";
        size_t n = 4;
        for (const char* c = k_set[i].name; *c; c++) var[n++] = (char)toupper((unsigned char)*c);
        var[n] = 0;
        const char* e = getenv(var);
        if (e && *e) store(i, atoi(e));
    }
    s_ready = 1;
}

int lbp_setting_default(lbp_setting_id id) { return k_set[id].def; }

int lbp_setting(lbp_setting_id id)
{
    if (!s_ready) load();
    return s_value[id];
}

void lbp_setting_set(lbp_setting_id id, int value)
{
    if (!s_ready) load();
    store(id, value);
    /* written beside the old one first: a crash half way loses nothing */
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s.new", path());
    FILE* f = fopen(tmp, "w");
    if (!f) return;
    for (int i = 0; i < LBP_SETTING_COUNT; i++)
        fprintf(f, "%s = %d\n", k_set[i].name, s_value[i]);
    if (fclose(f)) return;
    remove(path());
    rename(tmp, path());
}
