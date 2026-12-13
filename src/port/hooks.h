/* What tools/relift.py adds to the lifted game code. */
#ifndef LBP_HOOKS_H
#define LBP_HOOKS_H
#include <string.h>
extern "C" float lbp_frame_step(float chosen);
extern "C" void lbp_frame_end(float step);
extern "C" void lbp_game_settings(ppu_context* ctx);
extern "C" void lbp_creature(ppu_context* ctx);
extern "C" int  lbp_refuse_state(ppu_context* ctx);
extern "C" void lbp_checkpoint(ppu_context* ctx);
extern "C" void lbp_mixer_volume(ppu_context* ctx);
extern "C" int  lbp_switch(ppu_context* ctx);

static inline float lbp_guest_float(uint32_t a)
{
    uint32_t b = vm_read32(a);
    float f;
    memcpy(&f, &b, 4);
    return f;
}
static inline void lbp_set_guest_float(uint32_t a, float f)
{
    uint32_t b;
    memcpy(&b, &f, 4);
    vm_write32(a, b);
}

#define LBP_HOOK_STEP(a) \
    lbp_set_guest_float((uint32_t)(a), lbp_frame_step(lbp_guest_float((uint32_t)(a))))
#define LBP_HOOK_FRAME_END(step_at) \
    do { lbp_game_settings(ctx); lbp_frame_end(lbp_guest_float((uint32_t)(step_at))); ctx->fpr[13] = -1.0; } while (0)
#endif
