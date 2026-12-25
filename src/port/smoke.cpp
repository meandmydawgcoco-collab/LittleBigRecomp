// smoke.cpp: a step of the smoke simulation waits for the one before it.
//
// The game moves its smoke in about 45 SPU jobs a step, handed out through two queues in turns, and both steps work
// in the same buffers. func_00463CE8 starts a step without waiting for the last one. On a PS3 the last one is long
// finished; here two steps started close together ran at the same time, and the smoke's movement blew up into streaks
// across the screen. So wait for the other queue's jobs first, with the game's own wait for a job group (14 and 15,
// as func_00466688 does). LBP_SMOKE_WAIT=0 leaves it out.
#ifndef LBP_V130
#include "ppu_recomp.h"
#include <cstdlib>

extern "C" void lbp_smoke_wait(ppu_context* ctx)
{
    static const bool off = getenv("LBP_SMOKE_WAIT") && atoi(getenv("LBP_SMOKE_WAIT")) == 0;
    if (off) return;
    const uint32_t state = vm_read32((uint32_t)ctx->gpr[2] - 0x77F0u);
    const uint32_t queue = vm_read32(state + 0x48u);
    if (queue > 1u || !vm_read32(state + 0x260u + (15u - queue) * 8u + 4u)) return;
    const ppu_context before = *ctx;
    ctx->gpr[3] = 15u - queue;
    ctx->gpr[4] = 0;
    ctx->lr = 0x00463CE8u;
    func_00465D20(ctx);
    *ctx = before;
}
#endif
