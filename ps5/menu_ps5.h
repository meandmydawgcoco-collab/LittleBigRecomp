/* src/port/menu.c on the PS5: the few Windows calls its shared parts use, done with POSIX. The parts that
 * draw, read the pad and show the menu are menu_ps5.inc's. */
#ifndef LBP_MENU_PS5_H
#define LBP_MENU_PS5_H
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

typedef long LONG;
typedef uint32_t DWORD;
typedef unsigned long long ULONGLONG;
#define InterlockedOr(p, v) __atomic_fetch_or((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedExchange(p, v) __atomic_exchange_n((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedIncrement(p) __atomic_add_fetch((p), 1, __ATOMIC_SEQ_CST)

static inline ULONGLONG GetTickCount64(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (ULONGLONG)t.tv_sec * 1000u + (ULONGLONG)t.tv_nsec / 1000000u;
}
#define GetTickCount() ((DWORD)GetTickCount64())

/* the game ends and starts again (a community level, back to the story), or just ends (Quit) */
void lbp_ps5_restart(void);
void lbp_ps5_quit(void);
#define WM_CLOSE 0x10
#define PostMessageA(window, message, w, l) lbp_ps5_restart()

/* UTF-8 to and from the menu's wide strings */
#define CP_UTF8 65001
static inline int MultiByteToWideChar(int cp, int flags, const char* in, int n_in, wchar_t* out, int room)
{
    (void)cp; (void)flags; (void)n_in;
    int n = 0;
    const unsigned char* s = (const unsigned char*)in;
    while (*s && n + 1 < room) {
        uint32_t c = *s++;
        int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (more) c &= 0x3Fu >> more;
        for (; more && (*s & 0xC0) == 0x80; more--) c = c << 6 | (*s++ & 0x3Fu);
        out[n++] = (wchar_t)c;
    }
    out[n++] = 0;
    return n;
}
static inline int WideCharToMultiByte(int cp, int flags, const wchar_t* in, int n_in, char* out, int room,
                                      const char* deflt, int* used)
{
    (void)cp; (void)flags; (void)n_in; (void)deflt; (void)used;
    int n = 0;
    for (; *in; in++) {
        uint32_t c = (uint32_t)*in;
        char b[4];
        int k = c < 0x80 ? (b[0] = (char)c, 1)
              : c < 0x800 ? (b[0] = (char)(0xC0 | c >> 6), b[1] = (char)(0x80 | (c & 63)), 2)
              : (b[0] = (char)(0xE0 | c >> 12), b[1] = (char)(0x80 | (c >> 6 & 63)), b[2] = (char)(0x80 | (c & 63)), 3);
        if (n + k + 1 > room) break;
        memcpy(out + n, b, (size_t)k);
        n += k;
    }
    out[n++] = 0;
    return n;
}

/* sdl_ps5.c */
uint32_t lbp_ps5_pad_buttons(void);
void lbp_ps5_pad_hold(int hold);
void lbp_ps5_pad_sticks(int* lx, int* ly);
void lbp_ps5_log(const char* line);
#endif
