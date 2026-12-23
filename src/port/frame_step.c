/* How long one frame simulates, and when the next one starts.
 *
 * The game has one speed per frame, not per second: characters, physics and
 * scripts all move by what a console's frame of 1/30 s stands for, whatever
 * step its local host (func_00145158) sends; only some clocks follow the step.
 * Measured by the player's place against the clock: a run is 29 units a frame
 * at 30 and at 45 frames a second. So every frame is a console's, and the right
 * speed is its 29.97 a second; any other rate is fast or slow motion.
 *
 * Films show one picture a frame too, while their sound plays at its own speed:
 * any faster and the sound piles up until Bink's buffer is full and the player
 * cuts 128 samples out of it, a click (a hundred in 20 seconds at 60 frames a
 * second, still some at 30.00). So a film gets the console's rate at any limit.
 *
 * Frames start on a steady beat, and a late one is made up for by the next few.
 * tools/relift.py puts both calls into the lifted code. */
#include "settings.h"
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#define STEP       (1001.0f / 30.0f)
#define STEP_UNIT  (75.0f / 255.0f)    /* what one more in the packet stands for */
#define LONGEST    75.0f
#define MAKE_UP    70.0                /* ms of lateness the next frames may win back */

extern uint8_t* vm_base;                /* the game's memory, big-endian */
static volatile float s_busy = 25.0f;  /* average ms a frame takes without our wait */
lbp_frame_stats lbp_stats;

static double now_ms(void)
{
#ifdef _WIN32
    static double per_ms;
    LARGE_INTEGER t;
    if (per_ms == 0.0) { QueryPerformanceFrequency(&t); per_ms = (double)t.QuadPart / 1000.0; }
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / per_ms;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1e6;
#endif
}

double lbp_now_ms(void) { return now_ms(); }

static void wait_until(double t)
{
    double left;
#ifdef _WIN32
    static __thread HANDLE timer;
    if (!timer) timer = CreateWaitableTimerExW(NULL, NULL, 2 /* high resolution */, TIMER_ALL_ACCESS);
    while ((left = t - now_ms()) > 0.0) {
        if (left > 0.7 && timer) {
            LARGE_INTEGER due;
            due.QuadPart = -(LONGLONG)((left - 0.5) * 10000.0);
            SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE);
            WaitForSingleObject(timer, 100);
        } else YieldProcessor();
    }
#else
    while ((left = t - now_ms()) > 0.0) {
        struct timespec d = { 0, (long)((left > 20.0 ? 20.0 : left) * 1e6) };
        nanosleep(&d, NULL);
    }
#endif
}

/* the step the host sends for the next frame, in place of the one it chose */
float lbp_frame_step(float chosen)
{
    (void)chosen;
    return STEP + STEP_UNIT * 0.5f;    /* the packet rounds down */
}

static uint32_t guest(uint32_t at)
{
    uint32_t v;
    memcpy(&v, vm_base + at, 4);
    return __builtin_bswap32(v);
}

/* How a film's frames go: 0 without one, else what to stretch them by. The
 * first in Bink's list of sounds has where it writes, where it reads and how
 * much it holds; with less than three chunks (1920 samples) of room the film
 * waits a little for its sound. */
static float film_pace(void)
{
#ifdef LBP_V130
    if (vm_base) return 0.0f;   /* 1.30 keeps Bink's sound list elsewhere, not found yet: at the 30 limit films get the console's rate anyway */
#endif
    const uint32_t s = guest(0x00AF4408u + 4);
    if (!s) return 0.0f;
    const uint32_t size = guest(s + 8), chunk = 3840u * guest(s + 0x2C);
    uint32_t held = guest(s) - guest(s + 0x18);
    if ((int32_t)held < 0) held += size;
    { static int log = -1; static double last;
      if (log < 0) log = getenv("LBP_FILM_LOG") != NULL;
      if (log && now_ms() - last > 500.0) {
          last = now_ms();
          fprintf(stderr, "[film] list %08X size %u chunk %u held %u (w %08X r %08X)\n",
                  s, size, chunk, held, guest(s), guest(s + 0x18));
      } }
    return size > 8 * chunk && held > size - 3 * chunk ? 1.1f : 1.0f;
}

/* Research: LBP_SPLIT=<address> leaves out the main loop's call at that address
 * every other frame, to tell the calls that move the world from those that draw. */
static unsigned s_frame_no;
int lbp_split_skip(unsigned lr)
{
    static unsigned want = 1;
    static double after;   /* LBP_SPLIT_AFTER: seconds from the start before it begins */
    if (want == 1) {
        const char* e = getenv("LBP_SPLIT"); want = e ? (unsigned)strtoul(e, NULL, 16) : 0;
        e = getenv("LBP_SPLIT_AFTER"); after = now_ms() + (e ? atof(e) * 1000.0 : 0.0);
    }
    return want && lr == want && (s_frame_no & 1) && now_ms() > after;
}

static int s_paced;     /* the frame about to be shown has waited already */

/* at the end of a frame */
void lbp_frame_end(float unused)
{
    s_paced = 1;
    static double beat, woke;
    s_frame_no++;
    const int limit = lbp_setting(LBP_FPS_LIMIT);
    float step = limit == 30 ? STEP : limit > 0 ? 1000.0f / (float)limit : 1.0f;
    step *= 100.0f / (float)lbp_setting(LBP_GAME_SPEED);
    const float film = film_pace();
    if (film > 0.0f) step = STEP * film;
    (void)unused;
    double now = now_ms();
    if (woke > 0.0) {
        double busy = now - woke;
        if (busy > LONGEST) busy = LONGEST;
        s_busy += ((float)busy - s_busy) * 0.05f;
    }
    /* a long stop isn't made up for */
    /* "Pause in the background": the game waits here, the frame it was on stays up */
#ifdef _WIN32
    /* ... and "Pause while this menu is open" (not during films: their sound runs on) */
#define LBP_HOLD() ((lbp_setting(LBP_PAUSE_UNFOCUSED) && lbp_game_in_background()) || \
                    (lbp_setting(LBP_PAUSE_IN_MENU) && lbp_menu_open() && film <= 0.0f))
    if (LBP_HOLD()) {
        while (LBP_HOLD()) Sleep(15);
        now = now_ms();
        beat = now;
    }
#undef LBP_HOLD
#endif
    beat += step;
    if (beat < now - MAKE_UP || beat > now + 200.0) beat = now;
    wait_until(beat);
    now = now_ms();
    if (woke > 0.0) {
        const float frame = (float)(now - woke);
        lbp_stats.frame_ms += (frame - lbp_stats.frame_ms) * 0.05f;
        lbp_stats.step_ms = STEP;
        lbp_stats.busy_ms = s_busy;
        lbp_stats.worst_ms = frame > lbp_stats.worst_ms ? frame : lbp_stats.worst_ms * 0.99f;
        lbp_stats.frames++;
        static int log = -1;
        if (log < 0) log = getenv("LBP_FRAME_LOG") != NULL;
        if (log) {
            static int n; static double t, sum, steps, worst;
            n++; sum += frame; steps += STEP; if (frame > worst) worst = frame;
            if (now - t > 2000.0) {
                fprintf(stderr, "[frames] %.1f fps, speed %.3f, busy %.1f ms, worst %.1f ms\n",
                        n * 1000.0 / sum, steps / sum, s_busy, worst);
                n = 0; sum = steps = worst = 0.0; t = now;
            }
        }
    }
    woke = now;
}

/* before every picture is shown, whichever of the game's loops made it. The opening film has one of its
 * own, run while the game loads behind it, that never gets to lbp_frame_end: it showed a picture a
 * refresh, twice as fast as it should, at any limit (#13). */
void lbp_before_flip(void)
{
    static double beat;
    const int paced = s_paced;
    s_paced = 0;
    const float film = film_pace();
    if (paced || film <= 0.0f) return;
    const double now = now_ms();
    beat += STEP * film;
    if (beat < now - MAKE_UP || beat > now + 200.0) beat = now;
    wait_until(beat);
}
