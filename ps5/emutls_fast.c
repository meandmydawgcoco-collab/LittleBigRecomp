/* emutls_fast.c: a quick way to a thread's own copy of a __thread variable.
 *
 * The PS5 toolchain has no native thread-local storage, so every access calls compiler-rt's __emutls_get_address,
 * which calls into libkernel for the thread's table: 3-4% of the time of the game's main thread and of the job
 * workers. Linked with --wrap=__emutls_get_address, this remembers the answers per thread. A thread is told apart by
 * the pointer at fs:0 (the x86-64 ABI's thread pointer); the first use of each variable still goes the long way.
 * LBP_EMUTLS_FAST=0 in the environment turns it off. */
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct { size_t size, align; uintptr_t index; void* value; } control;   /* compiler-rt's __emutls_control */
extern void* __real___emutls_get_address(control*);

enum { THREADS = 256, WAYS = 8, VARS = 192 };
typedef struct { uintptr_t key; pthread_t self; void* p[VARS]; } entry;
static entry g_e[THREADS] __attribute__((aligned(64)));
static int g_on;                     /* 0 not decided, 1 on, -1 off */
static pthread_key_t g_key;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
#define ENDING ((void*)1)

static inline uintptr_t me(void) { uintptr_t v; __asm__("movq %%fs:0, %0" : "=r"(v)); return v; }
static inline unsigned slot(uintptr_t k) { return (unsigned)((k >> 4) * 0x9E3779B1u >> 24) & (THREADS - 1); }

/* The thread is ending and compiler-rt will free its copies: forget them, and remember nothing more for it. */
static void at_end(void* v) {
    if (v != ENDING) { entry* e = v; memset(e->p, 0, sizeof e->p); __atomic_store_n(&e->key, 0, __ATOMIC_RELEASE); }
    pthread_setspecific(g_key, ENDING);
}
static void setup(void) {
    const char* s = getenv("LBP_EMUTLS_FAST");
    const int ok = !(s && s[0] == '0') && me() && !pthread_key_create(&g_key, at_end);
    __atomic_store_n(&g_on, ok ? 1 : -1, __ATOMIC_RELEASE);
}
static __attribute__((noinline)) void* slow(control* c) {
    void* r = __real___emutls_get_address(c);
    if (!__atomic_load_n(&g_on, __ATOMIC_ACQUIRE)) pthread_once(&g_once, setup);
    if (__atomic_load_n(&g_on, __ATOMIC_ACQUIRE) < 0 || c->index >= VARS) return r;
    entry* e = pthread_getspecific(g_key);
    if (e == ENDING) return r;
    const uintptr_t k = me();
    if (!e) {
        const unsigned h = slot(k);
        for (unsigned i = 0; i < WAYS && !e; i++) {
            entry* t = &g_e[(h + i) & (THREADS - 1)]; uintptr_t none = 0;
            if (__atomic_load_n(&t->key, __ATOMIC_ACQUIRE) == k) {   /* two live threads with one fs:0: not a thread pointer after all */
                __atomic_store_n(&g_on, -1, __ATOMIC_RELEASE); return r; }
            if (__atomic_compare_exchange_n(&t->key, &none, k, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) e = t;
        }
        if (!e) return r;                                            /* no room here: this thread keeps the long way */
        if (pthread_setspecific(g_key, e)) { __atomic_store_n(&e->key, 0, __ATOMIC_RELEASE); return r; }
    }
    e->p[c->index] = r;
    return r;
}
void* __wrap___emutls_get_address(control* c) {
    const uintptr_t i = __atomic_load_n(&c->index, __ATOMIC_ACQUIRE), k = me();
    if (__builtin_expect(g_on > 0 && i - 1 < VARS - 1, 1)) {
        const unsigned h = slot(k);
        for (unsigned n = 0; n < WAYS; n++) {
            entry* e = &g_e[(h + n) & (THREADS - 1)];
            if (e->key == k) { void* r = e->p[i]; if (__builtin_expect(r != 0, 1)) return r; break; }
        }
    }
    return slow(c);
}
