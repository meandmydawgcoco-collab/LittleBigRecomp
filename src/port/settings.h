/* The port's own settings: kept in settings.ini, changed while playing. */
#ifndef LBP_SETTINGS_H
#define LBP_SETTINGS_H
#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LBP_FULLSCREEN,
    LBP_FPS_LIMIT,        /* 0: as fast as the PC can */
    LBP_VSYNC,
    LBP_STRETCH,
    LBP_RESOLUTION,       /* percent of the PS3's 1280x720 */
    LBP_TEXTURES,         /* anisotropic filtering, 0: as on the PS3 */
    LBP_SHOW_FPS,         /* 1: pictures a second, 2: with times */
    LBP_VOLUME,           /* percent */
    LBP_MUSIC, LBP_EFFECTS, LBP_AMBIENCE, LBP_VOICES,   /* percent, the game's own sound groups */
    LBP_RUMBLE,           /* percent */
    LBP_TILT,             /* percent of a SIXAXIS, 0 leaves the pad's motion out */
    LBP_DEADZONE_L,       /* percent of the stick's way */
    LBP_DEADZONE_R,
    LBP_STICK_SPEED,      /* percent */
    LBP_SWAP_STICKS,
    LBP_BIND_FIRST,       /* what each PS3 button is on, a lbp_source (controls.c) */
    LBP_BIND_CROSS = LBP_BIND_FIRST, LBP_BIND_CIRCLE, LBP_BIND_SQUARE, LBP_BIND_TRIANGLE,
    LBP_BIND_L1, LBP_BIND_R1, LBP_BIND_L2, LBP_BIND_R2, LBP_BIND_L3, LBP_BIND_R3,
    LBP_BIND_START, LBP_BIND_SELECT,
    LBP_BIND_LAST = LBP_BIND_SELECT,
    LBP_GAME_SPEED,       /* cheats from here (cheats.cpp); percent */
    LBP_JUMP, LBP_WALK_SPEED,               /* percent */
    LBP_FLY, LBP_LIVES, LBP_INVINCIBLE, LBP_ALL_LEVELS, LBP_HIDE_HUD,
    LBP_SKIP_FILMS,
    LBP_NOCLIP,           /* the left stick moves you through anything */
    LBP_FREE_CAMERA,      /* the right stick moves the view, L2 and R2 zoom */
    LBP_PAUSE_UNFOCUSED,  /* the game waits while its window isn't in front */
    LBP_MUTE_UNFOCUSED,
    LBP_TROPHY_POPUP,     /* a trophy won shows in the corner */
    LBP_UNLIMITED_THERMO, /* create mode: the level limits made four times as large */
    LBP_UNLOCK_ALL,       /* every Popit item in the profile (1.30; unlock.c, on the next start) */
    LBP_NO_BUBBLE_FX,     /* 1.30: no sparkle when a score bubble is collected (RPCS3's "Disable Score Bubble FX") */
    LBP_NO_BLUR,          /* 1.30: no motion blur or depth of field (RPCS3's "Disable Blur") */
    LBP_PAUSE_IN_MENU,    /* the game waits while the settings menu is open */
    LBP_VOICE_LANGUAGE,   /* 0: the disc's own, else one of the languages in voices.c */
    LBP_SETTING_COUNT
} lbp_setting_id;

int  lbp_setting(lbp_setting_id id);
int  lbp_setting_default(lbp_setting_id id);
void lbp_setting_set(lbp_setting_id id, int value);   /* takes effect at once and is saved */

typedef struct { float frame_ms, step_ms, busy_ms, worst_ms; unsigned frames; } lbp_frame_stats;
extern lbp_frame_stats lbp_stats;

void lbp_voices_install(void);   /* voices.c */

int  lbp_menu_open(void);              /* the menu has the pad and the keys */
int  lbp_game_has_focus(void);
int  lbp_game_in_background(void);
extern const char* const lbp_source_names[];
extern const int lbp_source_count;
void lbp_controls_install(void);

#ifdef __cplusplus
}
#endif
#endif
