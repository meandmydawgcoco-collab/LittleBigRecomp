/* The app's half of split.h: the game's code is /app0/lbp.ps5.prx, which the player makes from their own game, so the
 * app itself holds none of it. */
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include "split.h"

const void* lbp_game_table; uint64_t lbp_game_table_count;   /* ppu_loader.cpp's function_table */
void* lbp_game_wait;                                         /* job_wait.cpp's func_0037F27C */
extern void* lbp_port_table[]; void lbp_port_table_fill(void);   /* gen_slots.py */
extern const uint32_t port_slots_count; extern const uint64_t port_names_hash;
int sceKernelLoadStartModule(const char* path, size_t size, const void* argument, uint32_t flags, void* option, int* result);

/* Did the file arrive whole? The PC tool ends it with a mark, its length and a checksum: a library cut short on its
 * way could take the console down, so the PS5's loader never gets to see one. */
static int whole(const char* path)
{
    FILE* file = fopen(path, "rb");
    if (!file) return 0;
    uint64_t end[3] = {0}, hash = 0xCBF29CE484222325ULL, left;
    int good = fseeko(file, -(off_t)sizeof end, SEEK_END) == 0 && fread(end, sizeof end, 1, file) == 1
               && end[0] == GAME_FILE_END && (uint64_t)ftello(file) == end[1] + sizeof end && end[1] % 8 == 0;
    static uint64_t words[1 << 17];
    rewind(file);
    for (left = good ? end[1] : 0; left;) {
        const size_t n = left < sizeof words ? left : sizeof words;
        if (fread(words, 1, n, file) != n) { good = 0; break; }
        for (size_t i = 0; i < n / 8; ++i) { hash = (hash ^ words[i]) * 0x100000001B3ULL; hash ^= hash >> 32; }
        left -= n;
    }
    fclose(file);
    return good && hash == end[2];
}

/* NULL when the game's code is in place, else what to tell the player. */
const char* lbp_load_game(const char* path, char* line, size_t size)
{
    static struct lbp_code code;
    int result = 0;
    FILE* f = fopen(path, "rb");
    if (!f) return "The game file lbp.ps5.prx is missing. Make it on your PC with the tool from the same download page, then copy it to this app's folder.";
    fclose(f);
    if (!whole(path)) return "The game file lbp.ps5.prx is damaged or didn't copy fully. Copy it again, or make a new one on your PC.";
    lbp_port_table_fill();
    code.magic = LBP_CODE_ASKED; code.size = sizeof code;
    code.names = port_slots_count; code.names_hash = port_names_hash; code.port = lbp_port_table;
    const int module = sceKernelLoadStartModule(path, sizeof code, &code, 0, NULL, &result);
    const int ok = code.magic == LBP_CODE_GIVEN;
    snprintf(line, size, "the game's code file: module %#x, start %#x, %s, %llu functions", (unsigned)module, (unsigned)result,
             ok ? "in place" : "NOT in place", ok ? (unsigned long long)*code.function_table_count : 0ull);
    if (!ok) return "The PS5 couldn't use the game file lbp.ps5.prx. Make a new one with the tool of this same version.";
    lbp_game_table = code.function_table; lbp_game_table_count = *code.function_table_count; lbp_game_wait = code.wait_for_jobs;
    return NULL;
}
