/* Force-included in the PS5 build (-include): what the PS5's FreeBSD-based C
 * library lacks next to Linux, for the runtime's POSIX paths. */
#ifndef LBP_PS5_COMPAT_H
#define LBP_PS5_COMPAT_H
#include <sys/types.h>
#include <sys/mman.h>
#include <netinet/in.h>
#include <time.h>
#ifndef MAP_NORESERVE
#define MAP_NORESERVE 0          /* FreeBSD never reserves swap for a mapping up front */
#endif
/* clock_gettime is a system call on the PS5. The SPU decrementer, the PPU timebase and the RSX thread read the
 * monotonic and real-time clocks thousands of times a frame, so those come from the TSC (ps5/ps5_libc_extra.c). */
#ifdef __cplusplus
extern "C" {
#endif
int lbp_ps5_clock_gettime(clockid_t clock, struct timespec* ts);
#ifdef __cplusplus
}
#endif
#define clock_gettime lbp_ps5_clock_gettime
#ifndef TIME_UTC
#define TIME_UTC 1
static inline int lbp_ps5_timespec_get(struct timespec* ts, int base)
{
    return base == TIME_UTC && clock_gettime(CLOCK_REALTIME, ts) == 0 ? base : 0;
}
#define timespec_get lbp_ps5_timespec_get
#endif
#ifdef __cplusplus
extern "C" {
#endif
/* runtime/platform/win32_compat.c */
void WakeByAddressAll(void* address);
void WakeByAddressSingle(void* address);
#ifdef __cplusplus
}
#endif
#ifdef __linux__   /* the player's PC tool (ps5/maker) compiles the game's code with Zig's musl headers: this is what the PS5's own call it */
#include <stdio.h>
#undef stderr
#ifdef __cplusplus
extern "C" FILE* __stderrp;
#else
extern FILE* __stderrp;
#endif
#define stderr __stderrp
#endif
#endif
