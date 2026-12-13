/* In a counting build (LBP_PGO=gen): writes the counts between LBP_PGO_FROM and
 * LBP_PGO_TO seconds after the start to LLVM_PROFILE_FILE. */
#ifdef LBP_PGO_GEN
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>
extern int  __llvm_profile_write_file(void);
extern void __llvm_profile_reset_counters(void);

static DWORD WINAPI write_counts(LPVOID unused)
{
    (void)unused;
    const char *a = getenv("LBP_PGO_FROM"), *b = getenv("LBP_PGO_TO");
    const int from = a ? atoi(a) : 30, to = b ? atoi(b) : 200;
    Sleep((DWORD)from * 1000u);
    __llvm_profile_reset_counters();
    Sleep((DWORD)(to - from) * 1000u);
    fprintf(stderr, "[pgo] counts written: %d\n", __llvm_profile_write_file());
    return 0;
}
__attribute__((constructor)) static void start(void) { CreateThread(NULL, 0, write_counts, NULL, 0, NULL); }
#endif
