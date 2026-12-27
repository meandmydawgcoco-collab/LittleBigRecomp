/* emutls_fast.c: a quick way to a thread's own copy of a __thread variable.
 *
 * The PS5 toolchain has no native thread-local storage, so every access calls compiler-rt's __emutls_get_address,
 * which calls into libkernel for the thread's table: 3-4% of the time of the game's main thread and of the job
 * workers. Linked with --wrap=__emutls_get_address, this remembers the answers per thread. A thread is told apart by
 * a word of its control block, at fs:0 (the x86-64 ABI's pointer to itself) or the one that holds what pthread_self()
 * returns (the PS5: fs:16, its fs:0 is 0), whichever is there; the first use of each variable still goes the long way.
 * Only threads that say so are remembered: the main one (emutls_fast_begin) and those the game's side starts, whose
 * pthread_create link.sh turns into lbp_pthread_create. They are forgotten as they end, before compiler-rt frees
 * their copies. LBP_EMUTLS_FAST=0 in the environment turns it off. */
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { size_t size, align; uintptr_t index; void* value; } control;   /* compiler-rt's __emutls_control */
extern void* __real___emutls_get_address(control*);

enum { THREADS = 1024, WAYS = 8, VARS = 192 };
typedef struct { uintptr_t key; void* p[VARS]; } entry;
static entry g_e[THREADS] __attribute__((aligned(64)));
static int g_on;                     /* 0 not decided, 1 on, -1 switched off, -2 no thread pointer */
static unsigned g_threads, g_full;

static uintptr_t g_word;             /* which word */
static inline uintptr_t word(uintptr_t at) { uintptr_t v; __asm__("movq %%fs:(%1), %0" : "=r"(v) : "r"(at)); return v; }
static inline uintptr_t me(void) { return word(g_word); }
static inline unsigned slot(uintptr_t k) { return (unsigned)((k >> 4) * 0x9E3779B1u >> 22) & (THREADS - 1); }
static entry* find(uintptr_t k) {
    const unsigned h = slot(k);
    for (unsigned n = 0; n < WAYS; n++) {
        entry* e = &g_e[(h + n) & (THREADS - 1)];
        if (__atomic_load_n(&e->key, __ATOMIC_RELAXED) == k) return e;
    }
    return NULL;
}
void* __wrap___emutls_get_address(control* c) {
    const uintptr_t i = __atomic_load_n(&c->index, __ATOMIC_ACQUIRE);
    if (__builtin_expect(g_on > 0, 1)) {
        entry* e = find(me());
        if (__builtin_expect(e && i - 1 < VARS - 1, 1)) {
            void* r = e->p[i];
            return __builtin_expect(r != 0, 1) ? r : (e->p[i] = __real___emutls_get_address(c));
        }
    }
    return __real___emutls_get_address(c);   /* (gives the variable its index the first time) */
}

/* A thread that has ended: a later one can get the same pointer. */
static void forget(void* unused) {
    (void)unused;
    for (entry* e; g_on > 0 && (e = find(me()));) { memset(e->p, 0, sizeof e->p); __atomic_store_n(&e->key, 0, __ATOMIC_RELEASE); }
}
void emutls_fast_begin(void) {
    if (!g_on) {                         /* the main thread, before there are others */
        const char* s = getenv("LBP_EMUTLS_FAST");
        const uintptr_t self = (uintptr_t)pthread_self();
        int ok = 0;
        for (uintptr_t at = 0; at <= 32 && !ok; at += 8) if (word(at) && word(at) == self) { g_word = at; ok = 1; }
        if (!ok && word(0) && *(uintptr_t*)word(0) == word(0)) { g_word = 0; ok = 1; }
        g_on = s && s[0] == '0' ? -1 : ok ? 1 : -2;
    }
    if (g_on < 0) return;
    const uintptr_t k = me();
    forget(NULL);
    const unsigned h = slot(k);
    for (unsigned n = 0; n < WAYS; n++) {
        uintptr_t none = 0;
        if (__atomic_compare_exchange_n(&g_e[(h + n) & (THREADS - 1)].key, &none, k, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
            __atomic_fetch_add(&g_threads, 1, __ATOMIC_RELAXED); return; }
    }
    __atomic_fetch_add(&g_full, 1, __ATOMIC_RELAXED);   /* no room here: this thread keeps the long way */
}

/* ---- the threads' stacks ----
 * The runtime asks for 256 MB each, on a PC only addresses. Here a stack is real memory, out of the 448 MB that the
 * game file, the system's libraries and every other thread share: the first few threads took all of it, the rest got
 * 1 MB scraps, and later ones could get none. So a big one is 8 MB of direct memory (a pool of gigabytes) at an address of
 * its own, with nothing mapped below it. An ended thread's is used again after five seconds: by then the kernel has
 * long let go of it. */
#include <sys/types.h>
#include <time.h>
size_t sceKernelGetDirectMemorySize(void);
int sceKernelAllocateDirectMemory(off_t start, off_t end, size_t len, size_t align, int type, off_t* phys);
int sceKernelMapDirectMemory(void** addr, size_t len, int prot, int flags, off_t phys, size_t align);

enum { STACKS = 192 };
#define STACK_SIZE ((size_t)8 << 20)
#define STACK_BASE 0x3000000000ull       /* the guest space is at 64 GB, malloc's heap at 128, the driver's memory at 256 */
static struct { void* at; int busy; time_t ended; } g_stack[STACKS];
static int g_stacks;
static pthread_mutex_t g_stack_lock = PTHREAD_MUTEX_INITIALIZER;
static time_t seconds(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec; }

static int take_stack(void) {            /* its number, or -1 */
    int k = -1;
    pthread_mutex_lock(&g_stack_lock);
    const time_t now = seconds();
    for (int i = 0; i < g_stacks && k < 0; i++) if (!g_stack[i].busy && now - g_stack[i].ended > 5) k = i;
    if (k < 0 && g_stacks < STACKS) {
        off_t phys = 0;
        void* at = (void*)(uintptr_t)(STACK_BASE + (uint64_t)g_stacks * 2 * STACK_SIZE);
        if (sceKernelAllocateDirectMemory(0, (off_t)sceKernelGetDirectMemorySize(), STACK_SIZE, 2u << 20, 0, &phys) >= 0 &&
            sceKernelMapDirectMemory(&at, STACK_SIZE, 0x03, 0x10 /* fixed */, phys, 2u << 20) >= 0)
            g_stack[k = g_stacks++].at = at;
    }
    if (k >= 0) g_stack[k].busy = 1;
    pthread_mutex_unlock(&g_stack_lock);
    return k;
}
static void give_stack(int k) {
    pthread_mutex_lock(&g_stack_lock);
    g_stack[k].ended = seconds();
    g_stack[k].busy = 0;
    pthread_mutex_unlock(&g_stack_lock);
}
int lbp_ps5_stacks(int* made) {          /* for the log */
    int n = 0;
    for (int i = 0; i < g_stacks; i++) n += g_stack[i].busy;
    *made = g_stacks;
    return n;
}

typedef struct { void* (*run)(void*); void* arg; int stack; } start;
static void ended(void* stack) { forget(NULL); if ((intptr_t)stack >= 0) give_stack((int)(intptr_t)stack); }
static void* started(void* v) {
    const start s = *(start*)v; void* r; free(v);
    emutls_fast_begin();
    pthread_cleanup_push(ended, (void*)(intptr_t)s.stack);   /* pthread_exit comes by here too */
    r = s.run(s.arg);
    pthread_cleanup_pop(1);
    return r;
}
int lbp_pthread_create(pthread_t* t, const pthread_attr_t* a, void* (*run)(void*), void* arg) {
    start* s = malloc(sizeof *s);
    if (!s) return pthread_create(t, a, run, arg);
    s->run = run; s->arg = arg; s->stack = -1;
    size_t asked = 0;
    pthread_attr_t mine;
    if (a && pthread_attr_getstacksize(a, &asked) == 0 && asked >= (1u << 20) && (s->stack = take_stack()) >= 0) {
        int detached = PTHREAD_CREATE_JOINABLE;
        pthread_attr_getdetachstate(a, &detached);
        pthread_attr_init(&mine);
        pthread_attr_setdetachstate(&mine, detached);
        int r = pthread_attr_setstack(&mine, g_stack[s->stack].at, STACK_SIZE);
        if (!r) r = pthread_create(t, &mine, started, s);
        pthread_attr_destroy(&mine);
        if (!r) return 0;
        give_stack(s->stack);
        s->stack = -1;
    }
    const int r = pthread_create(t, a, started, s);
    if (r) free(s);
    return r;
}

/* For the log (no printing in here: stderr may use thread variables itself). */
int emutls_fast_state(unsigned* threads, unsigned* full, uintptr_t* words) {
    *threads = g_threads; *full = g_full;
    for (int i = 0; i < 4; i++) words[i] = word(8 * (uintptr_t)i);
    words[4] = (uintptr_t)pthread_self(); words[5] = g_word;
    return g_on;
}
