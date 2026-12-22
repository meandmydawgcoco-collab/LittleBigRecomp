/* The few C library functions the PS5's libc doesn't have, which the runtime uses. */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

/* _setjmp/_longjmp: setjmp without the signal mask (the SPU code's halts). Our own pair: the buffer holds the
 * return address, rbx, rsp, rbp, r12-r15 and the SSE/x87 control words, and is only ever filled and read by them. */
__asm__(
    ".text\n"
    ".globl _setjmp\n"
    ".type _setjmp,@function\n"
    "_setjmp:\n"
    "    movq (%rsp), %rdx\n"
    "    movq %rdx, 0(%rdi)\n"
    "    movq %rbx, 8(%rdi)\n"
    "    leaq 8(%rsp), %rdx\n"
    "    movq %rdx, 16(%rdi)\n"
    "    movq %rbp, 24(%rdi)\n"
    "    movq %r12, 32(%rdi)\n"
    "    movq %r13, 40(%rdi)\n"
    "    movq %r14, 48(%rdi)\n"
    "    movq %r15, 56(%rdi)\n"
    "    stmxcsr 64(%rdi)\n"
    "    fnstcw 68(%rdi)\n"
    "    xorl %eax, %eax\n"
    "    ret\n"
    ".size _setjmp, .-_setjmp\n"
    ".globl _longjmp\n"
    ".type _longjmp,@function\n"
    "_longjmp:\n"
    "    movl %esi, %eax\n"
    "    testl %eax, %eax\n"
    "    jnz 1f\n"
    "    incl %eax\n"
    "1:  movq 8(%rdi), %rbx\n"
    "    movq 16(%rdi), %rsp\n"
    "    movq 24(%rdi), %rbp\n"
    "    movq 32(%rdi), %r12\n"
    "    movq 40(%rdi), %r13\n"
    "    movq 48(%rdi), %r14\n"
    "    movq 56(%rdi), %r15\n"
    "    ldmxcsr 64(%rdi)\n"
    "    fldcw 68(%rdi)\n"
    "    jmpq *0(%rdi)\n"
    ".size _longjmp, .-_longjmp\n");

/* only the guest pointer trap asks, and it's off on the PS5 (PS3_NO_GUEST_PTR_TRAP) */
void* sbrk(intptr_t more)
{
    (void)more;
    errno = ENOMEM;
    return (void*)-1;
}

/* UTC broken-down time to seconds since 1970 */
time_t timegm(struct tm* t)
{
    long long y = (long long)t->tm_year + 1900, m = t->tm_mon;
    y += m / 12; m %= 12;
    if (m < 0) { m += 12; y--; }
    /* days from civil (Howard Hinnant's algorithm) */
    const long long yy = y - (m < 2), era = (yy >= 0 ? yy : yy - 399) / 400, yoe = yy - era * 400;
    const long long mp = (m + 9) % 12, doy = (153 * mp + 2) / 5 + t->tm_mday - 1;
    const long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy, days = era * 146097 + doe - 719468;
    return (time_t)(days * 86400 + (long long)t->tm_hour * 3600 + (long long)t->tm_min * 60 + t->tm_sec);
}

/* a file that's gone once closed, in the app's folder */
FILE* tmpfile(void)
{
    static unsigned n;
    char path[128];
    for (int tries = 0; tries < 100; tries++) {
        snprintf(path, sizeof path, "/app0/tmp-%d-%u", (int)getpid(), __atomic_add_fetch(&n, 1, __ATOMIC_RELAXED));
        if (access(path, F_OK) == 0) continue;
        FILE* f = fopen(path, "w+b");
        if (f) unlink(path);
        return f;
    }
    return NULL;
}

#include <time.h>
#include <stdint.h>
uint64_t sceKernelReadTsc(void);
uint64_t sceKernelGetTscFrequency(void);
/* clock_gettime is a system call on the PS5. The SPU decrementer, the PPU timebase and the RSX thread read the
 * monotonic and real-time clocks thousands of times a frame (about 8% of the SPU workers' time went to it), so those
 * two clocks come from the TSC instead, a user-mode read. Each is lined up once with the kernel's own clock, so a
 * deadline made from it means the same to pthread_cond_timedwait and the like; the TSC's drift against them is a few
 * parts per million. Other clocks (a thread's CPU time) still ask the kernel. */
int lbp_ps5_clock_gettime(clockid_t clock, struct timespec* ts)
{
    if (clock != CLOCK_MONOTONIC && clock != CLOCK_REALTIME) return clock_gettime(clock, ts);
    static uint64_t freq;
    static int64_t offset[2];   /* kernel clock minus TSC time, in ns: monotonic, real-time */
    static int ready[2];
    if (!freq) freq = sceKernelGetTscFrequency();
    const uint64_t t = sceKernelReadTsc();
    const int64_t ns = (int64_t)((t / freq) * 1000000000ull + (t % freq) * 1000000000ull / freq);
    const int k = clock == CLOCK_REALTIME;
    if (!__atomic_load_n(&ready[k], __ATOMIC_ACQUIRE)) {
        struct timespec now;
        if (clock_gettime(clock, &now) != 0) return -1;
        __atomic_store_n(&offset[k], (int64_t)now.tv_sec * 1000000000ll + now.tv_nsec - ns, __ATOMIC_RELAXED);
        __atomic_store_n(&ready[k], 1, __ATOMIC_RELEASE);
    }
    const int64_t v = ns + __atomic_load_n(&offset[k], __ATOMIC_RELAXED);
    ts->tv_sec = (time_t)(v / 1000000000ll);
    ts->tv_nsec = (long)(v % 1000000000ll);
    return 0;
}
