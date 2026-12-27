/* LittleBigPlanet on the PS5: start-up. The app folder (/app0) holds the player's own files, never
 * shipped with the app:
 *   game/EBOOT.elf      their decrypted game program (tools/extract_iso.py on the PC makes it)
 *   hdd/PS3_GAME        their disc's PS3_GAME folder
 *   hdd/game, hdd/home  the game's install data, update and saves, as the PC version keeps them
 *   dev_flash           the PS3 system files RPCS3 unpacked from Sony's update
 * Everything the game writes lands in hdd/, like on the PC. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <pthread_np.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <signal.h>
#include <sys/time.h>
#include <ucontext.h>
#include <sys/param.h>
#include <sys/cpuset.h>
#include <time.h>
#include <unistd.h>

#define APP "/app0"

int sceKernelUsleep(unsigned int microseconds);
int sceSystemServiceHideSplashScreen(void);
int sceKernelAvailableFlexibleMemorySize(size_t* available);     /* what thread stacks and the system's libraries share */
int sceKernelConfiguredFlexibleMemorySize(size_t* configured);
unsigned cellGcm_flip_request_count(void);   /* cellGcmSys.c: the game's flips so far */
extern const char* g_hle_inflight[64];
unsigned ppu_prof_gpr(int idx, int reg);
void spu_coh_report(void (*out)(const char*));
int ppu_prof_chain(int idx, char* out, int size);   /* its registers and callers */
int ppu_prof_snapshot(int idx, unsigned* tid, unsigned* cia, const char** name);       /* ppu_hle.cpp: the system call each game thread is in */
int sceSystemServiceLoadExec(const char* path, const char* const* argv);
int lbp_main(int argc, char** argv);      /* boot_main.cpp's main, renamed when linking */

/* a line in /app0/lbp-ps5-log.txt, kept short and flushed at once so a crash leaves it */
void lbp_ps5_log(const char* line)
{
    int fd = open(APP "/lbp-ps5-log.txt", O_WRONLY | O_CREAT | O_APPEND, 0666);
    if (fd < 0) return;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    char stamp[32];
    int n = snprintf(stamp, sizeof stamp, "%6ld.%03ld ", (long)t.tv_sec, t.tv_nsec / 1000000);
    (void)write(fd, stamp, (size_t)n);
    (void)write(fd, line, strlen(line));
    (void)write(fd, "\n", 1);
    close(fd);
}

static void logf_(const char* format, ...)
{
    char line[512];
    va_list args;
    va_start(args, format);
    vsnprintf(line, sizeof line, format, args);
    va_end(args);
    lbp_ps5_log(line);
}

/* what is left of the small pool that thread stacks and the system's libraries share, logged */
void lbp_ps5_small_pool(const char* where)
{
    size_t left = 0, whole = 0;
    if (sceKernelAvailableFlexibleMemorySize(&left) == 0 && sceKernelConfiguredFlexibleMemorySize(&whole) == 0)
        logf_("small pool, %s: %u of %u KB left", where, (unsigned)(left >> 10), (unsigned)(whole >> 10));
}

/* the driver is linked in: PS5_Vulkan's RADV */
typedef void (*vk_void_function)(void);
extern vk_void_function vk_icdGetInstanceProcAddr(void* instance, const char* name) __attribute__((weak));
void* lbp_ps5_vulkan_resolver(void) { return (void*)vk_icdGetInstanceProcAddr; }

static int is_dir(const char* path) { struct stat s; return stat(path, &s) == 0 && S_ISDIR(s.st_mode); }
static int is_file(const char* path) { struct stat s; return stat(path, &s) == 0 && S_ISREG(s.st_mode); }

/* The runtime reads its options in constructors (src/port/defaults.c is 101), so these go first. A
 * setting the player put in /app0/lbp-env.txt (NAME=value lines) wins over these. */
__attribute__((constructor(100))) static void lbp_ps5_environment(void)
{
    const int fd = open(APP "/lbp-ps5-log.txt", O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd >= 0) close(fd);
    lbp_ps5_small_pool("start");
    FILE* f = fopen(APP "/lbp-env.txt", "r");
    if (f) {
        char line[512];
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            char* eq = strchr(line, '=');
            if (line[0] == '#' || !eq) continue;
            *eq = 0;
            setenv(line, eq + 1, 1);
        }
        fclose(f);
    }
    setenv("PS3_VFS_ROOT", APP "/hdd", 0);
    setenv("PS3_HDD0_ROOT", APP "/hdd", 0);
    setenv("PS3_DEV_FLASH", APP "/dev_flash", 0);
    setenv("PS3_TROPHY_ROOT", APP, 0);     /* trophies/NPWR00160.json */
#ifdef LBP_V130
    setenv("PS3_GAME_PATCH", "1", 0);
#endif
    /* the title's own shaders on the Vulkan draw engine, shown on the TV */
    setenv("PS3RECOMP_VK_GUEST_PROGRAMS", "1", 0);
    setenv("PS3RECOMP_VK_WINDOW", "1", 0);
    setenv("PS3RECOMP_VK_DIRECT_PRESENT", "1", 0);
    setenv("PS3RECOMP_FULLSCREEN", "1", 0);
    setenv("VK_DRAW_BATCH", "1", 0);
    /* the game asks SPURS for 5 SPUs and its jobs fill them all frame: 8 lanes run it ~1 fps faster while moving */
    setenv("SPURS_LANES", "8", 0);
    /* start job managers only when the game asks, as the PS3 does: without it about 1 start in 50 froze while loading */
    setenv("SPURS_IDLE_PROBE", "0", 0);
    setenv("SPU_LOCKLINE_SPIN", "1", 0);   /* lockline as a plain spin lock, no kernel calls: 27.0 -> 27.2 fps moving */
    setenv("PS3RECOMP_SPU_LIVE_HOLDERS", "1", 0);   /* a write to a line no SPU waits for skips the search: ~0.4 fps */
    /* a diagnostic that reserves the low 4 GB: the PS5's own allocator lives there */
    setenv("PS3_NO_GUEST_PTR_TRAP", "1", 0);
    setenv("LBP_SETTINGS", APP "/settings.ini", 0);
}

/* the menu's Quit: back to the home screen */
void lbp_ps5_quit(void)
{
    lbp_ps5_log("quit from the menu");
    (void)sceSystemServiceLoadExec("exit", NULL);
    for (;;) sceKernelUsleep(100000);
}

/* the menu's community levels and Back to the story: the game starts again, reading levels/next.txt */
void lbp_ps5_restart(void)
{
    lbp_ps5_log("starting again");
    (void)sceSystemServiceLoadExec(APP "/eboot.bin", NULL);
    lbp_ps5_quit();             /* if the PS5 wouldn't: the player opens it again */
}

/* back to the home screen when the game ends */
void catchReturnFromMain(int status)
{
    logf_("finished with %d", status);
    (void)sceSystemServiceLoadExec("exit", NULL);
    for (;;) sceKernelUsleep(100000);
}

size_t sceKernelGetDirectMemorySize(void) __attribute__((weak));

int sceKernelAllocateDirectMemory(off_t start, off_t end, size_t len, size_t align, int type, off_t* phys);
int sceKernelMapDirectMemory(void** addr, size_t len, int prot, int flags, off_t phys, size_t align);

/* the game's 4 GB guest space (boot_main.cpp): ordinary reservations that big are refused, so it's direct memory,
 * write-back for the CPU, mapped in one piece and zeroed (the game expects untouched memory to read as 0) */
void* lbp_ps5_guest_memory(size_t size)
{
    const size_t align = 2u << 20, len = (size + align - 1) & ~(align - 1);
    off_t phys = 0;
    void* at = NULL;
    int r = sceKernelAllocateDirectMemory(0, (off_t)sceKernelGetDirectMemorySize(), len, align, 0 /* WB onion */, &phys);
    if (r < 0) { logf_("memory: no %zu MB of direct memory (0x%08x)", len >> 20, (unsigned)r); return NULL; }
    /* at a fixed place: a mapping given no address goes in the 4 GB window at 8 GB that the Vulkan driver keeps for
     * its own GPU buffers (and its device memory starts at 256 GB), so 64 GB up, or the next free 64 GB step */
    for (uint64_t base = UINT64_C(0x1000000000); base < UINT64_C(0x4000000000); base += UINT64_C(0x1000000000)) {
        at = (void*)(uintptr_t)base;
        r = sceKernelMapDirectMemory(&at, len, 0x03 /* CPU read + write */, 0x10 /* fixed */, phys, align);
        if (r == 0) break;
    }
    if (r < 0) { logf_("memory: the direct memory couldn't be mapped (0x%08x)", (unsigned)r); return NULL; }
    for (size_t done = 0; done < len; done += 64u << 20) memset((char*)at + done, 0, len - done < (64u << 20) ? len - done : 64u << 20);
    logf_("memory: guest space %zu MB at %p", len >> 20, at);
    return at;
}

/* what the PS5 lets this app reserve, logged once at start (the game wants its 4 GB guest space in one piece) */
static void memory_probe(void)
{
    static const struct { const char* name; int prot, flags; } kinds[] = {
        { "rw", PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON },
        { "none", PROT_NONE, MAP_PRIVATE | MAP_ANON },
    };
    for (int k = 0; k < 2; k++)
        for (unsigned gb = 1; gb <= 5; gb++) {
            const size_t size = (size_t)gb << 30;
            void* m = mmap(NULL, size, kinds[k].prot, kinds[k].flags, -1, 0);
            logf_("memory: %s %u GB: %s (%d)", kinds[k].name, gb, m == MAP_FAILED ? "refused" : "ok", m == MAP_FAILED ? errno : 0);
            if (m != MAP_FAILED) munmap(m, size);
        }
    if (sceKernelGetDirectMemorySize) logf_("memory: direct memory %d MB", (int)(sceKernelGetDirectMemorySize() >> 20));
}

/* the busiest named threads since the last call, by each one's own CPU clock: which one holds the frame rate down
 * (a thread near 100% is the limit). The PS5 refuses the kernel's process list, so threads add their clock here
 * when they are named (ps3emu/thread_name.h). */
#define CPU_THREADS 256
static struct { clockid_t clock; char name[24]; uint64_t last; int tid; } cpu_th[CPU_THREADS];
static int cpu_n;
static uint64_t cpu_last_at, cpu_last_all;

void lbp_ps5_thread_clock(clockid_t clock, const char* name)
{
    const int k = __atomic_fetch_add(&cpu_n, 1, __ATOMIC_ACQ_REL);
    if (k >= CPU_THREADS) return;
    snprintf(cpu_th[k].name, sizeof cpu_th[k].name, "%s", name);
    cpu_th[k].clock = clock;
    cpu_th[k].tid = pthread_getthreadid_np();
}

static uint64_t clock_us(clockid_t c)
{
    struct timespec t;
    return clock_gettime(c, &t) == 0 ? (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u : UINT64_MAX;
}

static void cpu_line(char* line, size_t size)
{
    const uint64_t at = clock_us(CLOCK_MONOTONIC), all = clock_us(CLOCK_PROCESS_CPUTIME_ID);
    const int n = cpu_n < CPU_THREADS ? cpu_n : CPU_THREADS;
    int pct[CPU_THREADS];
    const uint64_t span = at - cpu_last_at;
    for (int i = 0; i < n; i++) {
        const uint64_t now = clock_us(cpu_th[i].clock);
        pct[i] = now == UINT64_MAX || !cpu_last_at || !cpu_th[i].last ? -1 : (int)((now - cpu_th[i].last) * 100u / span);
        cpu_th[i].last = now == UINT64_MAX ? 0 : now;
    }
    if (!cpu_last_at || all == UINT64_MAX) {
        snprintf(line, size, "  cpu: %d named threads (counting from now)", n);
    } else {
        int w = snprintf(line, size, "  cpu: all %d%% of a core, %d named:", (int)((all - cpu_last_all) * 100u / span), n);
        for (int shown = 0; shown < 8 && w < (int)size - 40; shown++) {
            int best = -1;
            for (int i = 0; i < n; i++) if (pct[i] >= 0 && (best < 0 || pct[i] > pct[best])) best = i;
            if (best < 0) break;
            w += snprintf(line + w, size - (size_t)w, " %.20s %d%%;", cpu_th[best].name, pct[best]);
            pct[best] = -1;
        }
    }
    cpu_last_at = at;
    cpu_last_all = all;
}

/* test builds: LBP_PROF=<seconds> samples where the CPU is, about 1000 times a second of CPU time, starting that long
 * after start, into /app0/lbp-prof.txt (one address a line, after the address main has, to match against the linked
 * program's symbols on the PC). SIGPROF goes to the thread that used the time. */
int main(void);
#define PROF_MAX 65536
static uint64_t prof_rip[PROF_MAX];
static int prof_tid[PROF_MAX];
static uint64_t prof_ret[PROF_MAX];   /* the word at the stack top: in a system library's leaf, where it was called from */
static unsigned prof_n;
static int prof_state;   /* 0 off, 1 waiting, 2 sampling, 3 written */
static uint64_t prof_at;

static void prof_hit(int sig, siginfo_t* info, void* context)
{
    (void)sig; (void)info;
    const unsigned k = __atomic_fetch_add(&prof_n, 1, __ATOMIC_RELAXED);
    if (k < PROF_MAX) {
        prof_rip[k] = (uint64_t)((ucontext_t*)context)->uc_mcontext.mc_rip;
        prof_tid[k] = pthread_getthreadid_np();
        prof_ret[k] = *(const uint64_t*)((ucontext_t*)context)->uc_mcontext.mc_rsp;
    }
}

static void prof_tick(int seconds)
{
    if (prof_state == 0) {
        const char* e = getenv("LBP_PROF");
        prof_state = e && atoi(e) > 0 ? 1 : 3;
        prof_at = e ? (uint64_t)atoi(e) : 0;
    }
    if (prof_state == 1 && (uint64_t)seconds >= prof_at) {
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = prof_hit;
        sa.sa_flags = SA_SIGINFO | SA_RESTART;
        sigemptyset(&sa.sa_mask);
        struct itimerval every = { { 0, 1000 }, { 0, 1000 } };
        const int a = sigaction(SIGPROF, &sa, NULL), b = a == 0 ? setitimer(ITIMER_PROF, &every, NULL) : -1;
        logf_("prof: %s", b == 0 ? "sampling" : strerror(errno));
        prof_state = b == 0 ? 2 : 3;
        prof_at = (uint64_t)seconds;
    } else if (prof_state == 2 && (uint64_t)seconds >= prof_at + 10) {
        struct itimerval off;
        memset(&off, 0, sizeof off);
        setitimer(ITIMER_PROF, &off, NULL);
        sceKernelUsleep(100000);
        const unsigned n = prof_n < PROF_MAX ? prof_n : PROF_MAX;
        FILE* f = fopen(APP "/lbp-prof.txt", "w");
        if (f) {
            fprintf(f, "main %p samples %u over %ds\n", (void*)main, n, seconds - (int)prof_at);
            const int named = cpu_n < CPU_THREADS ? cpu_n : CPU_THREADS;
            for (int i = 0; i < named; i++) fprintf(f, "thread %d %s\n", cpu_th[i].tid, cpu_th[i].name);
            for (unsigned i = 0; i < n; i++) fprintf(f, "%llx %d %llx\n", (unsigned long long)prof_rip[i], prof_tid[i], (unsigned long long)prof_ret[i]);
            fclose(f);
        }
        logf_("prof: %u samples written", n);
        prof_state = 3;
    }
}

/* test builds: LBP_FRAMES=1 times every frame the game asks for (a 1 ms watch on the flip count) and the heartbeat
 * says, every 10 s, how many there were, how many took longer than 34 ms (under 30 fps) or 50 ms, and the longest */
static int frames_on = -1;
static unsigned fr_n, fr_34, fr_50, fr_worst_us;
static void* frame_watch(void* arg)
{
    (void)arg;
    unsigned last = cellGcm_flip_request_count();
    uint64_t last_at = clock_us(CLOCK_MONOTONIC);
    for (;;) {
        sceKernelUsleep(1000);
        const unsigned now = cellGcm_flip_request_count();
        if (now == last) continue;
        const uint64_t at = clock_us(CLOCK_MONOTONIC);
        const unsigned us = (unsigned)(at - last_at) / (now - last);
        __atomic_fetch_add(&fr_n, now - last, __ATOMIC_RELAXED);
        if (us > 34000) __atomic_fetch_add(&fr_34, 1, __ATOMIC_RELAXED);
        if (us > 50000) __atomic_fetch_add(&fr_50, 1, __ATOMIC_RELAXED);
        if (us > fr_worst_us) fr_worst_us = us;
        last = now;
        last_at = at;
    }
    return NULL;
}

/* guest memory for the report: only addresses the game's own memory or its stacks have */
extern uint8_t* vm_base;
static unsigned guest_word(unsigned at)
{
    if ((at & 3) || !((at >= 0x10000 && at < 0x20000000) || (at >= 0xD0000000 && at < 0xD1000000))) return 0;
    const uint8_t* p = vm_base + at;
    return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}
static void guest_words(unsigned at, int n)
{
    if (!guest_word(at) && !guest_word(at + 4) && !guest_word(at + 0x28)) return;
    char line[460];
    int k = snprintf(line, sizeof line, "    %08X:", at);
    for (int i = 0; i < n && k < (int)sizeof line - 10; i++) k += snprintf(line + k, sizeof line - (size_t)k, " %X", guest_word(at + 4u * (unsigned)i));
    lbp_ps5_log(line);
}

/* every 10 s for the first 3 minutes, then every minute: how many frames the game has asked to show and what each of
 * its threads is waiting in, so a start that stops shows where (the PC's thread dump is Windows-only) */
static void* heartbeat(void* arg)
{
    (void)arg;
    for (int s = 0;;) {
        if (frames_on < 0) {
            const char* e = getenv("LBP_FRAMES");
            frames_on = e && e[0] == '1';
            pthread_t w;
            if (frames_on && pthread_create(&w, NULL, frame_watch, NULL) == 0) pthread_detach(w);
        }
        const int step = s < 180 || prof_state == 2 || frames_on ? 10 : 60;
        sceKernelUsleep((unsigned)step * 1000000u);
        s += step;
        char line[480];
        int n = snprintf(line, sizeof line, "heartbeat %ds: %u flips;", s, cellGcm_flip_request_count());
        if (s == 60) {
            extern int emutls_fast_state(unsigned*, unsigned*, uintptr_t*);
            unsigned threads, full; uintptr_t w[6]; const int on = emutls_fast_state(&threads, &full, w);
            n += snprintf(line + n, sizeof line - n, " quick thread variables %d, %u threads, %u without room, words %llX %llX %llX %llX self %llX at %u;", on, threads, full,
                          (unsigned long long)w[0], (unsigned long long)w[1], (unsigned long long)w[2], (unsigned long long)w[3],
                          (unsigned long long)w[4], (unsigned)w[5]);
        }
        size_t left = 0;
        extern int lbp_ps5_stacks(int*);     /* emutls_fast.c */
        int made = 0; const int busy = lbp_ps5_stacks(&made);
        sceKernelAvailableFlexibleMemorySize(&left);
        n += snprintf(line + n, sizeof line - (size_t)n, " %d of %d stacks, small pool %u MB;", busy, made, (unsigned)(left >> 20));
        for (int t = 0; t < 64 && n < (int)sizeof line - 40; t++)
            if (g_hle_inflight[t]) n += snprintf(line + n, sizeof line - (size_t)n, " t%d %s", t, g_hle_inflight[t]);
        lbp_ps5_log(line);
        if (frames_on) {
            const unsigned n_ = __atomic_exchange_n(&fr_n, 0, __ATOMIC_RELAXED), a = __atomic_exchange_n(&fr_34, 0, __ATOMIC_RELAXED),
                           b = __atomic_exchange_n(&fr_50, 0, __ATOMIC_RELAXED), w = fr_worst_us;
            fr_worst_us = 0;
            snprintf(line, sizeof line, "  frames: %.1f fps, %u over 34 ms, %u over 50 ms, longest %u ms", n_ / (double)step, a, b, w / 1000);
            lbp_ps5_log(line);
        }
        /* every guest thread: its name and the last place it called the system
           (a thread spinning in game code keeps the same place) */
        n = snprintf(line, sizeof line, "  threads:");
        for (int i = 0; i < 64 && n < (int)sizeof line - 48; i++) {
            unsigned tid, cia; const char* name;
            if (ppu_prof_snapshot(i, &tid, &cia, &name))
                n += snprintf(line + n, sizeof line - (size_t)n, " %u:%.12s@%X", tid, name, cia);
        }
        lbp_ps5_log(line);
        cpu_line(line, sizeof line);
        lbp_ps5_log(line);
        /* the game stopped asking for pictures: once, where every thread is, twice in a row to tell waiting from turning */
        static unsigned flips_was;
        static int still, told;
        const unsigned flips = cellGcm_flip_request_count();
        still = flips == flips_was ? still + 1 : 0;
        flips_was = flips;
        if (still >= 2 && told < 2) {
            told++;
            lbp_ps5_log("FROZEN: no picture for 20 s; every game thread:");
            for (int i = 0; i < 64; i++) {
                unsigned tid, cia; const char* name;
                char chain[420];
                if (!ppu_prof_snapshot(i, &tid, &cia, &name) || !ppu_prof_chain(i, chain, sizeof chain)) continue;
                snprintf(line, sizeof line, "  %u %.16s: %s", tid, name, chain);
                lbp_ps5_log(line);
                if (strncmp(name, "respump", 7) && strncmp(name, "Job Manager", 11)) continue;
                /* what these two wait for: the memory their registers name, and what that names in turn */
                const unsigned at = ppu_prof_gpr(i, strncmp(name, "respump", 7) ? 30 : 31);
                guest_words(at, 48);
                for (unsigned o = 0x68; o <= 0x74; o += 4) if (at) guest_words(guest_word(at + o), 24);
                /* the file being unpacked: its job sets the first word of the line at +8 when it's done */
                if (at && !strncmp(name, "respump", 7)) { const unsigned f = guest_word(at + 0x6c); if (f) { guest_words(guest_word(f + 8), 32); guest_words(guest_word(f + 0xc), 8); } }
            }
            spu_coh_report(lbp_ps5_log);
        }
        prof_tick(s);
    }
    return NULL;
}

/* the CPUs the game's threads may run on: a homebrew app can start on fewer than the system has, and LittleBigPlanet
 * runs dozens of threads, so it gets every CPU it's allowed */
static void widen_cpus(void)
{
    /* the PS5's kernel keeps a bigger CPU set than the SDK's cpuset_t (the call says "result too large"), so the
       sets are plain words, as many as the kernel takes */
    uint64_t mine[16], all[16];
    size_t size = 0;
    int got = -1, root = -1;
    for (size = 8; size <= sizeof mine; size *= 2) {
        memset(mine, 0, sizeof mine);
        got = cpuset_getaffinity(CPU_LEVEL_WHICH, CPU_WHICH_PID, -1, size, (cpuset_t*)mine);
        if (got == 0 || errno != ERANGE) break;
    }
    memset(all, 0, sizeof all);
    if (got == 0) root = cpuset_getaffinity(CPU_LEVEL_ROOT, CPU_WHICH_PID, -1, size, (cpuset_t*)all);
    int n_mine = 0, n_all = 0;
    for (int i = 0; i < 16; i++) { n_mine += __builtin_popcountll(mine[i]); n_all += __builtin_popcountll(all[i]); }
    logf_("cpus: app %d [%llx] (%s), system allows %d [%llx] (%s), set size %d", n_mine, (unsigned long long)mine[0],
          got == 0 ? "ok" : strerror(errno), n_all, (unsigned long long)all[0], root == 0 ? "ok" : strerror(errno), (int)size);
    if (got == 0 && root == 0 && n_all > n_mine) {
        const int set = cpuset_setaffinity(CPU_LEVEL_WHICH, CPU_WHICH_PID, -1, size, (const cpuset_t*)all);
        const char* why = set == 0 ? "ok" : strerror(errno);
        memset(mine, 0, sizeof mine);
        cpuset_getaffinity(CPU_LEVEL_WHICH, CPU_WHICH_PID, -1, size, (cpuset_t*)mine);
        n_mine = 0;
        for (int i = 0; i < 16; i++) n_mine += __builtin_popcountll(mine[i]);
        logf_("cpus: widened to %d [%llx] (%s)", n_mine, (unsigned long long)mine[0], why);
    }
}

/* a message the player sees, in the PS5's own notifications */
int sceKernelSendNotificationRequest(int device, void* request, size_t size, int blocking);
static void tell(const char* message)
{
    static struct { char unused[45], message[3075]; } request;
    snprintf(request.message, sizeof request.message, "%s", message);
    sceKernelSendNotificationRequest(0, &request, sizeof request, 0);
}

int main(void)
{
    lbp_ps5_log("LittleBigPlanet PS5: main reached");
    lbp_ps5_small_pool("main");
    if (freopen(APP "/lbp-ps5-stdout.txt", "w", stdout)) setvbuf(stdout, NULL, _IOLBF, 0);
    if (freopen(APP "/lbp-ps5-stderr.txt", "w", stderr)) setvbuf(stderr, NULL, _IOLBF, 0);
    const char* missing = !is_file(APP "/game/EBOOT.elf") ? "game/EBOOT.elf"
                        : !is_dir(APP "/hdd/PS3_GAME") ? "hdd/PS3_GAME (your disc's PS3_GAME folder)"
                        : !is_dir(APP "/dev_flash") ? "dev_flash (the PS3 system files from RPCS3)" : NULL;
    if (missing) {
        logf_("Missing in the app folder: %s. See PS5.md.", missing);
        (void)sceSystemServiceHideSplashScreen();
        return 1;
    }
    char* argv[] = { (char*)"LittleBigRecomp", (char*)APP "/game/EBOOT.elf", NULL };
    widen_cpus();
    { extern void emutls_fast_begin(void); emutls_fast_begin(); }
    pthread_t beat;
    if (pthread_create(&beat, NULL, heartbeat, NULL) == 0) pthread_detach(beat);
    {   /* the game's own code, which the player made on their PC (split_app.c) */
        extern const char* lbp_load_game(const char* path, char* line, size_t size);
        static char line[200];
        const char* why = lbp_load_game(APP "/lbp.ps5.prx", line, sizeof line);
        if (line[0]) lbp_ps5_log(line);
        if (why) { lbp_ps5_log(why); tell(why); (void)sceSystemServiceHideSplashScreen(); sceKernelUsleep(8000000); return 1; }
    }
    lbp_ps5_small_pool("game file loaded");
    lbp_ps5_log("starting the game");
    (void)sceSystemServiceHideSplashScreen();
    return lbp_main(2, argv);
}
