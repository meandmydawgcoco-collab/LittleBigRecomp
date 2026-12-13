#!/usr/bin/env python3
"""Lets the compiler keep the game's PPU registers in real ones.

    ppu_fast.py <src/recomp>      changes the generated files in place, once

1. Guest memory is read and written with volatile instead of relaxed atomic
   accesses. On x86-64 and arm64 both are one plain instruction of the full
   width, never left out or repeated; but the compiler takes an atomic one to
   touch any memory at all, so it wrote every register back before each guest
   access and read it again after.
2. Guest memory has C++ types of its own, so with -fstrict-aliasing (which the
   build gives these files alone) a guest store is known not to change a
   register. The vector registers are the only thing the generated code looks at
   through other types, and those pointers are marked for it.
3. With PPU_PLAY, a guest store no longer asks whether the two store
   diagnostics (barrier watch, null-page sweep) are armed, and finds a line
   shared with the SPUs by one byte (g_spu_coh_map).
4. Loads and stores relative to the stack pointer go straight to memory. The
   SPUs never share a line of a stack in this game: LBP_CHEAT_LOG=1 lists the
   memory they do share.
5. A branch to another piece of a function is a tail call, not a note in
   thread-local memory for the caller to act on.
"""
import re
import sys
from pathlib import Path

MARK = "/* tools/ppu_fast.py */"


STACK = "/* Stack slots */\n" + "".join(f"""static inline uint{n}_t vm_sp_read{n}_mm(const ppu_mm* m, uint64_t a) {{ return {"" if n == 8 else f"__builtin_bswap{n}"}(PPU_LD({n}, m->vb + (uint32_t)a)); }}
static inline void vm_sp_write{n}_mm(const ppu_mm* m, uint64_t a, uint{n}_t v) {{ PPU_ST({n}, m->vb + (uint32_t)a, {"" if n == 8 else f"__builtin_bswap{n}"}(v)); }}
""" for n in (8, 16, 32, 64)) + "\n"


def header(t):
    if MARK in t:
        return t
    start = t.index("#define VM_RAW_LD(")
    end = t.index("static inline void vm_raw_ld16(")
    t = (t[:start] + MARK + """
#ifdef __cplusplus
enum class ppu_g8 : uint8_t {};   enum class ppu_g16 : uint16_t {};
enum class ppu_g32 : uint32_t {}; enum class ppu_g64 : uint64_t {};
#else
typedef uint8_t ppu_g8 __attribute__((may_alias));   typedef uint16_t ppu_g16 __attribute__((may_alias));
typedef uint32_t ppu_g32 __attribute__((may_alias)); typedef uint64_t ppu_g64 __attribute__((may_alias));
#endif
typedef volatile ppu_g8  ppu_host8;
typedef volatile ppu_g16 ppu_host16 __attribute__((aligned(1)));
typedef volatile ppu_g32 ppu_host32 __attribute__((aligned(1)));
typedef volatile ppu_g64 ppu_host64 __attribute__((aligned(1)));
#define PPU_LD(n, p) ((uint##n##_t)*(ppu_host##n*)(p))
#define PPU_ST(n, p, v) (*(ppu_host##n*)(p) = (ppu_g##n)(v))
#define ppu_bits_uint16_t 16
#define ppu_bits_uint32_t 32
#define ppu_bits_uint64_t 64
#define PPU_LD_(n, p) PPU_LD(n, p)
#define PPU_ST_(n, p, v) PPU_ST(n, p, v)
#define VM_RAW_LD(T, ea) PPU_LD_(ppu_bits_##T, vm_base + (uint32_t)(ea))
#define VM_RAW_ST(T, ea, val) PPU_ST_(ppu_bits_##T, vm_base + (uint32_t)(ea), val)
/* vector registers seen as bytes, words or doublewords */
typedef uint32_t ppu_vw __attribute__((may_alias));
typedef uint64_t ppu_vd __attribute__((may_alias));
""" + t[end:])
    t, n = re.subn(r"if \(!\(ea & \du\)\) v = __atomic_load_n\(\(const uint(\d+)_t\*\)\(m->vb \+ ea\), __ATOMIC_RELAXED\);\n\s*else memcpy\(&v, m->vb \+ ea, \d\);",
                   r"v = PPU_LD(\1, m->vb + ea);", t)
    t, k = re.subn(r"if \(!\(ea & \du\)\) __atomic_store_n\(\(uint(\d+)_t\*\)\(m->vb \+ ea\), be, __ATOMIC_RELAXED\);\n\s*else memcpy\(m->vb \+ ea, &be, \d\);",
                   r"PPU_ST(\1, m->vb + ea, be);", t)
    t, a = re.subn(r"return __atomic_load_n\(m->vb \+ ea, __ATOMIC_RELAXED\);", "return PPU_LD(8, m->vb + ea);", t)
    t, b = re.subn(r"__atomic_store_n\(m->vb \+ ea, v, __ATOMIC_RELAXED\);", "PPU_ST(8, m->vb + ea, v);", t)
    old = "        __builtin_expect((g_barrier_sync_watch | g_null_sweep_hi) != 0, 0))\n"
    assert (n, k, a, b) == (3, 3, 1, 1) and old in t, (n, k, a, b)
    t = t.replace(old, """#ifdef PPU_PLAY
        __builtin_expect(g_spu_coh_map[ea >> 7], 0))
        return 0;
    return 1;
#else
        __builtin_expect((g_barrier_sync_watch | g_null_sweep_hi) != 0, 0))
""").replace("""(line & 7)) & 1u) return 0; }
    return 1;
}""", """(line & 7)) & 1u) return 0; }
    return 1;
#endif
}""")
    t = t.replace("/* Outside a lifted function: a fresh copy per access. */", STACK + "/* Outside a lifted function: a fresh copy per access. */")
    t = t.replace("extern uint8_t* vm_base;\n", "extern uint8_t* vm_base;\nextern unsigned char g_spu_coh_map[];   /* by 128-byte line: 1 once an SPU has shared it */\n", 1)
    assert "g_spu_coh_map[]" in t and "vm_sp_read32_mm" in t
    return t


def body(t):
    t = re.sub(r"uint32_t ?\* ?(\w+) ?= ?\(uint32_t\*\)&ctx->vr", r"ppu_vw* \1 = (ppu_vw*)&ctx->vr", t)
    t = re.sub(r"uint64_t ?\* ?(\w+) ?= ?\(uint64_t\*\)&ctx->vr", r"ppu_vd* \1 = (ppu_vd*)&ctx->vr", t)
    t = re.sub(r"\bvm_(read|write)(8|16|32|64)\((?=ctx->gpr\[1\](?: \+ -?0x[0-9A-Fa-f]+)?[,)])", r"vm_sp_\1\2_mm(&_mm, ", t)
    t = re.sub(r"\{ g_trampoline_fn = \(void\(\*\)\(void\*\)\)(func_\w+); return; \}", r"{ __attribute__((musttail)) return \1(ctx); }", t)
    return t.replace("(uint32_t*)&ctx->vr", "(ppu_vw*)&ctx->vr").replace("(uint64_t*)&ctx->vr", "(ppu_vd*)&ctx->vr")


def main():
    root = Path(sys.argv[1])
    for p in sorted(root.glob("ppu_recomp*")):
        if p.suffix not in (".h", ".cpp"):
            continue
        t = p.read_text(encoding="utf-8")
        new = header(t) if p.suffix == ".h" else body(t)
        if new != t:
            p.write_text(new, encoding="utf-8", newline="\n")
    print("done")


if __name__ == "__main__":
    main()
