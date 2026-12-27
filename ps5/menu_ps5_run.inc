/* src/port/menu.c on the PS5, in place of its window, XInput and thread (included at its end): the menu is
 * drawn into memory and shown over the game by the Vulkan backend (rsx_vulkan_backend_set_overlay), and
 * read from the DualSense. Touch pad + Options opens and closes it, like View + Menu on a PC. */
void rsx_vulkan_backend_set_overlay(const uint32_t* bgra, int x, int y, int w, int h);
void rsx_vulkan_backend_overlay_screen(int* w, int* h);

static void put(int x, int y) { rsx_vulkan_backend_set_overlay(s_canvas.px, x, y, s_canvas.w, s_canvas.h); }

enum { PS_OPTIONS = 0x8, PS_UP = 0x10, PS_RIGHT = 0x20, PS_DOWN = 0x40, PS_LEFT = 0x80, PS_L1 = 0x400, PS_R1 = 0x800,
       PS_TRIANGLE = 0x1000, PS_CIRCLE = 0x2000, PS_CROSS = 0x4000, PS_SQUARE = 0x8000, PS_TOUCH = 0x100000 };

static int pad_keys(void)
{
    static int before, held;
    static ULONGLONG since;
    const uint32_t b = lbp_ps5_pad_buttons();
    int lx, ly, now = 0;
    lbp_ps5_pad_sticks(&lx, &ly);
    if ((b & (PS_TOUCH | PS_OPTIONS)) == (PS_TOUCH | PS_OPTIONS)) now |= K_MENU;
    else if (s_open) {
        if ((b & PS_UP) || ly < -70) now |= K_UP;
        if ((b & PS_DOWN) || ly > 70) now |= K_DOWN;
        if ((b & PS_LEFT) || lx < -70) now |= K_LEFT;
        if ((b & PS_RIGHT) || lx > 70) now |= K_RIGHT;
        if (b & PS_CROSS) now |= K_OK;
        if (b & PS_CIRCLE) now |= K_BACK;
        if (b & PS_SQUARE) now |= K_RESET;
        if (b & PS_TRIANGLE) now |= K_FIND;
        if (b & PS_L1) now |= K_PREV;
        if (b & PS_R1) now |= K_NEXT;
    }
    int out = now & ~before;
    /* a direction held down repeats */
    const ULONGLONG ms = GetTickCount64();
    const int dir = now & (K_UP | K_DOWN | K_LEFT | K_RIGHT);
    if (dir != held) { held = dir; since = ms + 400; }
    else if (dir && ms >= since) { out |= dir; since = ms + 90; }
    before = now;
    return out;
}

static void apply(void)
{
    g_ps3_host_options.vsync = lbp_setting(LBP_VSYNC);
    g_ps3_host_options.stretch = lbp_setting(LBP_STRETCH);
    g_ps3_host_options.render_percent = lbp_setting(LBP_RESOLUTION);
    g_ps3_host_options.anisotropy = lbp_setting(LBP_TEXTURES);
    g_ps3_host_options.volume_percent = lbp_setting(LBP_VOLUME);
    g_ps3_host_options.rumble_percent = lbp_setting(LBP_RUMBLE);
}

static void* menu_thread(void* unused)
{
    (void)unused;
    const ULONGLONG start = GetTickCount64();
    { void lbp_http_early(void); lbp_http_early(); }   /* community_ps5.h: while there is memory for it */
    srand((unsigned)start);
    int sw = 0, sh = 0;
    for (;;) {                   /* until the game's picture is on the TV */
        rsx_vulkan_backend_overlay_screen(&sw, &sh);
        if (sw > 0 && sh > 0) break;
        usleep(100000);
    }
    lbp_ps5_log("menu ready: touch pad + Options");
    int shown = 0, was_open = -1, was_how = -1;
    ULONGLONG counted = 0;
    const ULONGLONG settled = GetTickCount64() + 1000, hint_until = GetTickCount64() + 12000;
    for (;;) {
        if (GetTickCount64() > settled) apply();
        int redraw = act_on(pad_keys() | script_keys(start));
        if (type_search() | levels_news()) redraw = 1;
        static int was_level; static ULONGLONG said_at;
        const int level = lbp_level_state(NULL, 0);
        if (level != was_level || (level == LBP_LV_GETTING && GetTickCount64() - said_at > 250)) {
            was_level = level; said_at = GetTickCount64(); redraw = 1;
        }
        static ULONGLONG polled;
        if (GetTickCount64() - polled > 1000) { polled = GetTickCount64(); lbp_trophies_poll(); }
        const wchar_t* toast = lbp_trophy_toast();
        const int hint = !toast && GetTickCount64() < hint_until;
        if (hint) toast = L"Touch pad + Options: settings";
        static int had_toast;
        if (!!toast != had_toast) { had_toast = !!toast; redraw = 1; }
        const int how = toast ? 3 : lbp_setting(LBP_SHOW_FPS), open = (int)s_open;
        rsx_vulkan_backend_overlay_screen(&sw, &sh);
        if (!open && !how) {
            if (shown) { rsx_vulkan_backend_set_overlay(NULL, 0, 0, 0, 0); shown = 0; }
            was_open = open; was_how = how;
            usleep(40000);
            continue;
        }
        if (open != was_open || how != was_how || !shown) redraw = 1;
        if (!open && GetTickCount64() - counted >= 500) redraw = 1;
        if (redraw) {
            s_scale = (float)sh / 720.0f;
            if (s_scale * (PANEL_W + 40) > (float)sw) s_scale = (float)sw / (PANEL_W + 40);
            if (open) {
                if (resize(&s_canvas, sw, sh)) {
                    const ULONGLONG t0 = GetTickCount64();
                    draw_menu();
                    const ULONGLONG t1 = GetTickCount64();
                    put(0, 0);
                    const ULONGLONG t2 = GetTickCount64();
                    dump_canvas();
                    if (getenv("LBP_MENU_DUMP")) {   /* tests */
                        char say[120];
                        snprintf(say, sizeof say, "menu page %d row %d: drawn in %d ms, shown in %d, picture in %d", s_tab, s_at[s_tab], (int)(t1 - t0), (int)(t2 - t1), (int)(GetTickCount64() - t2));
                        lbp_ps5_log(say);
                    }
                }
            } else {
                const int m = (int)(24 * s_scale);
                counted = GetTickCount64();
                if (how == 3 && resize(&s_canvas, (int)(460 * s_scale), (int)(44 * s_scale))) {
                    draw_toast(toast);
                    put(m, m);
                } else if (how != 3 && resize(&s_canvas, (int)((how == 2 ? 430 : 96) * s_scale), (int)(32 * s_scale))) {
                    draw_counter(how);
                    put(m, m);
                }
            }
            shown = 1;
            was_open = open; was_how = how;
        }
        usleep(open ? 12000 : 40000);
    }
    return NULL;
}

__attribute__((constructor)) static void lbp_menu_start(void)
{
    lbp_controls_install();
    lbp_voices_install();
    lbp_level_at_start();       /* before the game, or the line below, opens anything */
    if (!lbp_level_playing()) lbp_save_at_start();
    pthread_t t;
    pthread_create(&t, NULL, menu_thread, NULL);
}

int lbp_menu_open(void) { return s_open != 0; }
int lbp_game_in_background(void) { return 0; }
int lbp_game_has_focus(void) { return 1; }
