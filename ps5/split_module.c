/* The game's code as a file of its own (lbp.ps5.prx), made by the player from their own game. The app loads it with
 * sceKernelLoadStartModule, which calls _init with the app's struct.
 *
 * The generated code reaches everything outside it through the address table (GOT), and the linker was told that those
 * names are absolute zeros, so each has a slot there, left at 0: _init puts the app's addresses in. Calls between the
 * two halves cost what they cost in one program. */
#include <stddef.h>
#include "split.h"
extern void** port_slots[]; void port_slots_find(void);   /* gen_slots.py */
extern const uint32_t port_slots_count; extern const uint64_t port_names_hash;
extern const char function_table[]; extern const uint64_t function_table_count;
extern void lbp_wait_for_jobs(void) __asm__("_Z13func_0037F27CP11ppu_context");
typedef void (*ctor)(void);
extern const ctor __init_array_start[] __attribute__((weak, visibility("hidden"))), __init_array_end[] __attribute__((weak, visibility("hidden")));
int getpid(void);                          /* so the file needs libkernel, as every library does */

int _init(size_t size, void* argument)
{
    struct lbp_code* to = argument;
    if (size != sizeof *to || !to || to->magic != LBP_CODE_ASKED || to->size != sizeof *to) return -1;
    if (to->names != port_slots_count || to->names_hash != port_names_hash || !getpid()) return -2;
    port_slots_find();
    for (uint32_t i = 0; i < port_slots_count; i++) *port_slots[i] = to->port[i];
    __asm__ volatile("" ::: "memory");
    for (const ctor* c = __init_array_start; c < __init_array_end; c++) (*c)();   /* the SPU programs sign up here */
    to->function_table = function_table; to->function_table_count = &function_table_count;
    to->wait_for_jobs = (void*)lbp_wait_for_jobs;
    to->magic = LBP_CODE_GIVEN;
    return 0;
}
int _fini(size_t size, void* argument) { (void)size; (void)argument; return 0; }
