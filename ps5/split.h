/* What the app (split_app.c) and the game's code file (split_module.c) pass between them when it's loaded. */
#pragma once
#include <stdint.h>
#define LBP_CODE_ASKED 0x31454D414750424CULL   /* "LBPGAME1" */
#define LBP_CODE_GIVEN 0x32454D414750424CULL   /* "LBPGAME2": filled in */
#define GAME_FILE_END 0x31454D4147355350ULL    /* "PS5GAME1": then the length before it and a checksum of that */
struct lbp_code {
    uint64_t magic;
    uint32_t size, names;                  /* of this struct; how many port_names there are */
    uint64_t names_hash;                   /* both halves were made from the same list */
    void* const* port;                     /* what the game's code takes from the port, in port-names.txt's order */
    const void* function_table; const uint64_t* function_table_count; void* wait_for_jobs;   /* what it gives */
};
