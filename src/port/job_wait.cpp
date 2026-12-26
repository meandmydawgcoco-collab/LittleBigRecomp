// job_wait.cpp (1.30): the main thread's wait for the SPU helper jobs, without the busy loop.
//
// func_0037F27C waits for a job group: func_004D3730 takes the lowest of seven 16-bit progress counters
// (one per SPU worker) at [[job+4]] + 0x30 + 0x40 and compares it with the target at job+0, and while
// they fall short the game calls sys_timer_usleep (lr 0x0037F348 or 0x0037F3A8) and asks again.
// Measured: about 45% of every frame goes there, the check running about 7 million times a second.
//
// With LBP_JOB_WAIT=1 those sleeps instead wait for an SPU write to the counters' 128-byte line
// (ps3recomp's spu_ppu_wait_poke wakes it), at most 1 ms. The game's own check still decides when it's
// done, so nothing about the order of work changes: only how the main thread spends the wait.
#ifdef LBP_V130
#include "ppu_recomp.h"
#ifdef LBP_PS5   // the game's code is a file of its own there: ps5/split_app.c
extern "C" void (*lbp_game_wait)(ppu_context*);
#define func_0037F27C lbp_game_wait
#endif
#ifdef _WIN32
#include <windows.h>
#include <intrin.h>
#else
#include "win32_compat.h"   // QueryPerformanceCounter and WaitOnAddress, as ps3recomp has them off Windows
#include <immintrin.h>
#endif
#include <cstdint>
#include <cstdlib>
#include <cstdio>

extern "C" {
extern volatile uint32_t g_ppu_wait_line;
extern volatile long g_ppu_wait_seq;
extern int (*g_usleep_hook)(ppu_context* ctx, uint64_t usec);
}

static long s_waits, s_woken, s_timed_out, s_ready, s_spun;
static long long s_spin_ticks;      // LBP_JOB_SPIN_US as performance-counter ticks, 0 = sleep at once

static bool jobs_done(uint32_t block, uint32_t target)
{
    uint32_t lowest = 0xFFFF;
    for (uint32_t at = 2; at <= 0xE; at += 2) {
        const uint32_t count = vm_read16(block + at);
        if (count < lowest) lowest = count;
    }
    return lowest >= target;
}

static int lbp_job_wait(ppu_context* ctx, uint64_t usec)
{
    const uint32_t lr = (uint32_t)ctx->lr;
    if (lr != 0x0037F348u && lr != 0x0037F3A8u) return 0;
    const uint32_t job = (uint32_t)ctx->gpr[31];
    const uint32_t table = vm_read32(job + 4);
    if (!table) return 0;
    const uint32_t block = vm_read32(table) + 0x30u + 0x40u;
    const uint32_t target = vm_read16(job);
    if (jobs_done(block, target)) { s_ready++; return 1; }
    // watch first, then look again: a write between the two still wakes the wait below
    __atomic_store_n(&g_ppu_wait_line, block & ~127u, __ATOMIC_SEQ_CST);
    long seen = __atomic_load_n(&g_ppu_wait_seq, __ATOMIC_ACQUIRE);
    if (jobs_done(block, target)) {
        __atomic_store_n(&g_ppu_wait_line, 0u, __ATOMIC_RELAXED);
        s_ready++;
        return 1;
    }
    // a short spin first catches jobs that finish within microseconds, w/o a sleep's wake-up cost
    if (s_spin_ticks) {
        LARGE_INTEGER now, until;
        QueryPerformanceCounter(&until);
        until.QuadPart += s_spin_ticks;
        do {
            for (int i = 0; i < 16; i++) _mm_pause();
            if (__atomic_load_n(&g_ppu_wait_seq, __ATOMIC_ACQUIRE) != seen && jobs_done(block, target)) {
                __atomic_store_n(&g_ppu_wait_line, 0u, __ATOMIC_RELAXED);
                s_spun++;
                return 1;
            }
            QueryPerformanceCounter(&now);
        } while (now.QuadPart < until.QuadPart);
    }
    s_waits++;
    if (WaitOnAddress((volatile void*)&g_ppu_wait_seq, &seen, sizeof seen, 1)) s_woken++;
    else s_timed_out++;
    __atomic_store_n(&g_ppu_wait_line, 0u, __ATOMIC_RELAXED);
    (void)usec;
    if ((s_waits & 0xFFFF) == 0)
        fprintf(stderr, "[job-wait] waits %ld, woken %ld, timed out %ld, ready at once %ld, done while spinning %ld\n", s_waits, s_woken, s_timed_out, s_ready, s_spun);
    return 1;
}

extern "C" void lbp_job_wait_at_start(void)
{
    const char* on = getenv("LBP_JOB_WAIT");
    if (on && on[0] == '1') {
        g_usleep_hook = lbp_job_wait;
        const char* spin = getenv("LBP_JOB_SPIN_US");
        LARGE_INTEGER hz;
        QueryPerformanceFrequency(&hz);
        if (spin) s_spin_ticks = hz.QuadPart * atoi(spin) / 1000000;
        fprintf(stderr, "[job-wait] on: the main thread sleeps until the SPU jobs write their progress\n");
    }
}
#ifdef LBP_V130   // 1.01: smoke.cpp
// Smoke (the game's fluid jobs, "SPLUID0" and "SPLUID1"): func_00382E7C starts one step of it a frame, in turns on
// the two queues, and func_00382DAC only waited for the step before last. All steps work in the same buffers: a PS3
// was done with one long before the next, here two steps close together (a slow frame, then a fast one) could run at
// the same time, and the smoke's movement blew up into streaks across the screen. So wait for the other queue's
// step first, with the game's own wait for a job group (14 and 15, as func_00380D0C does when the game closes).

extern "C" void lbp_smoke_wait(ppu_context* ctx)
{
    static const bool off = getenv("LBP_SMOKE_WAIT") && atoi(getenv("LBP_SMOKE_WAIT")) == 0;
    if (off) return;
    const uint32_t queue = vm_read32(vm_read32((uint32_t)ctx->gpr[2] - 0x7344u));
    if (queue > 1u) return;
    const uint32_t group = vm_read32((uint32_t)ctx->gpr[2] - 0x73D0u) + (15u - queue) * 16u;
    if (!vm_read32(group + 4u)) return;     // no step of the other queue since the last wait
    static const bool log = getenv("LBP_SMOKE_LOG") != nullptr;
    LARGE_INTEGER a, b;
    if (log) QueryPerformanceCounter(&a);
    const ppu_context before = *ctx;
    ctx->gpr[3] = 15u - queue;
    ctx->gpr[4] = 0;
    ctx->lr = 0x00382E7Cu;
    func_0037F27C(ctx);
    *ctx = before;
    if (log) {
        static long n, late; static long long worst, sum;
        QueryPerformanceCounter(&b);
        const long long us = (b.QuadPart - a.QuadPart) / 10;
        n++; sum += us; if (us > 20) late++; if (us > worst) worst = us;
        if (n % 60 == 0) { fprintf(stderr, "[smoke] %ld steps, %ld waited, %lld us in all, longest %lld\n", n, late, sum, worst); worst = 0; }
    }
}
#endif
#endif
