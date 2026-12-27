/* How this game wants the runtime set up. A variable that is already set wins.
 * Before every other constructor, because some read theirs there. */
#include <stdint.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#endif

static void use(const char* name, const char* value)
{
#ifdef _WIN32
    /* Not getenv: boot_main.cpp's remembers the first answer it gives. */
    if (!GetEnvironmentVariableA(name, NULL, 0)) _putenv_s(name, value);
#else
    setenv(name, value, 0);
#endif
}

/* The game knows the PS3's first 16 console languages only. Told one added
 * after it came out (Polish 16, Portuguese of Brazil 17, English of the UK 18,
 * Turkish 19) it closes before its first picture, so a computer in one of those
 * gets the nearest language it has. PS3_LANG, when set, still wins. */
static void lbp_language(void)
{
#ifdef _WIN32
    if (GetEnvironmentVariableA("PS3_LANG", NULL, 0)) return;
    const unsigned prim = GetUserDefaultUILanguage() & 0x3FFu;
    if (prim == 0x09 || prim == 0x15 || prim == 0x1F) use("PS3_LANG", "en");   /* English of anywhere, Polish, Turkish */
    else if (prim == 0x16) use("PS3_LANG", "pt");                              /* Portuguese of Brazil too */
#else
    if (getenv("PS3_LANG")) return;
    const char* vars[] = { "LC_ALL", "LC_MESSAGES", "LANG" };
    for (unsigned i = 0; i < 3; i++) {
        const char* v = getenv(vars[i]);
        if (!v || !v[0] || !v[1]) continue;
        if ((v[0] == 'e' && v[1] == 'n') || (v[0] == 'p' && v[1] == 'l') || (v[0] == 't' && v[1] == 'r')) use("PS3_LANG", "en");
        else if (v[0] == 'p' && v[1] == 't') use("PS3_LANG", "pt");
        return;
    }
#endif
}

#ifndef _WIN32
__attribute__((constructor(101)))
#endif
static void lbp_defaults(void)
{
    /* FMOD relocates its codec and DSP plugins into local store at run time; no
     * static lift can exist for those addresses, so the SPU interpreter runs them. */
    use("SPU_INTERP_UNLIFTED", "1");
    /* LBP runs even single-player as a local network session over loopback
     * sockets; the offline libnet model leaves those calls unanswered. */
    use("PS3_NET_SOCKETS", "1");
    /* No PlayStation Eye. The runtime's pretend one hands out whole 640x480 frames, and opening the Popit
     * starts them: 1.30 unpacks each into a smaller buffer, over Sackboy's own mesh right behind it. */
    use("PS3_CAMERA", "0");
    /* The frame limiter keeps time in float32: counted from the computer's own
     * start, a few days of uptime make it stutter. A console is freshly on. */
    use("PS3_CLOCK_BOOT_S", "30");
    /* Objects read the scene's depth while they write theirs: one copy of it per
     * pass looks the same as one per object, at a third of the GPU time. */
    use("PS3RECOMP_ENG_DEPTH_PER_PASS", "1");
    /* The smoke simulation reads how fast everything moves from two 128x72 targets. */
    use("PS3RECOMP_ENG_STORE_SMALL", "16384");
    /* The next batch of drawing is prepared while the GPU works on the last one, instead of after it. */
    use("VK_BATCH_ASYNC", "1");
    /* A flip is shown when the game asks for it; the host's own clock showing the
     * same picture again only costs time. */
    use("PS3RECOMP_RSX_SINGLE_PRESENT", "1");
    /* Each helper thread is woken for its own work only, and as soon as the game
     * asks, not at the next check a millisecond later. */
    use("PS3RECOMP_SPURS_WORKER_WAKE", "1");
    use("PS3RECOMP_SPURS_STORE_WAKE", "1");
    /* Each helper remembers its own copy engine instead of asking for it, under a
     * lock shared by all of them, at every transfer: a quarter more frames. */
    use("SPU_MFC_LOOKUP_CACHE", "1");
    /* A picture counts as shown once it is, not at the next 60 Hz beat, and the
     * graphics thread starts when work arrives: the game waits for both, and
     * leaves that wait out of its own clock. */
    use("PS3RECOMP_GCM_FLIP_PACING", "adaptive");
    use("PS3RECOMP_GCM_PPU_PUT_KICK", "1");
    use("PS3RECOMP_GCM_SPU_PUT_KICK", "1");
    /* The RSX waits for the SPU jobs that write the moving shapes' vertices
     * (labels 0x430/0x440/0x450) before drawing them, as on the console:
     * drawing early showed stray grey triangles. The command ring then follows
     * the RSX on a wrap instead of waiting for it to finish the ring, which
     * would hold back those very jobs. 1000 ms is a safety bound only. */
    use("GCM_SEMA_ACQUIRE", "1");
    use("GCM_SEMA_ACQUIRE_ONLY", "430,440,450,4E0,4F0,500");
    /* The last three belong to the lights. Their jobs start on the RSX's word, once it has cleared the labels: a
     * job manager looked at without being asked (the idle probe) ran them before that, a frame out of step. */
    use("SPURS_IDLE_PROBE", "0");
    use("GCM_SEMA_ACQUIRE_MS", "1000");
    use("GCM_RECYCLE_CHASE", "1");
    /* A drawing side that is busy for long (a first shader build, a slow disk) is waited for, not overtaken: that
     * left the picture broken for the rest of the run. */
    use("GCM_FIFO_PATIENCE_MS", "60000");
    /* Without this a redirected output gets a line for every wait and event. */
    use("PS3_VERBOSE", "0");
    lbp_language();
#ifdef _WIN32
    /* Vulkan runs the title's own shaders on the draw engine the Mac version
     * uses; PS3RECOMP_RSX_BACKEND=d3d12 picks the Direct3D 12 one instead. */
    const char* backend = getenv("PS3RECOMP_RSX_BACKEND");
    if (backend && backend[0] == 'd') use("RSX_LIVE_DRAW", "1");
    use("PS3RECOMP_VK_GUEST_PROGRAMS", "1");
    use("PS3RECOMP_VK_WINDOW", "1");
    use("PS3RECOMP_VK_DIRECT_PRESENT", "1");
    use("VK_DRAW_BATCH", "1");
#endif
}

#ifdef _WIN32
/* Among the C runtime's own start-up calls, which all come before C++'s. */
void lbp_job_wait_at_start(void);

static int at_start(void)
{
    lbp_defaults();
#ifdef LBP_V130
    lbp_job_wait_at_start();     /* job_wait.cpp: off unless LBP_JOB_WAIT=1 */
#endif
    /* The display's own pixels: otherwise Windows stretches a smaller window on
     * a display scaled to 150%, and 1080p goes through 720p on its way out. */
    BOOL (WINAPI *aware)(HANDLE) = (BOOL (WINAPI*)(HANDLE))(void*)
        GetProcAddress(LoadLibraryA("user32.dll"), "SetProcessDpiAwarenessContext");
    if (aware) aware((HANDLE)(intptr_t)-4);    /* per monitor, version 2 */
    return 0;
}
__attribute__((section(".CRT$XIU"), used)) static int (*const s_at_start)(void) = at_start;
#endif
