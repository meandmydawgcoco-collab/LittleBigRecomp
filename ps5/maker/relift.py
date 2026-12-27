#!/usr/bin/env python3
"""Regenerate everything git-ignored from the decrypted EBOOT, on any system: the
import list, the function list, the lifted PPU tree, the HLE NID table, and
every SPU program LittleBigPlanet runs. Needs game/EBOOT.elf and the extracted
disc/ in place (see README).

    python tools/relift.py [ppu] [spu]        both when neither is named
    python tools/relift.py game               both, only what lbp.ps5.prx needs (the PC tool)
"""
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TOOLS = Path("ps3recomp/tools")
EBOOT = Path("game/EBOOT.elf")

# .text ends where the .lib.stub import trampolines end (0x83D1C4 + 307*0x20);
# everything above in the R-X segment is .rodata.
CODE_END = "0x74B21C"


def tool(name, *args):
    print(f"== {name}", flush=True)
    # the tools read and write UTF-8, which isn't Python's default on Windows
    env = dict(os.environ, PYTHONUTF8="1")
    subprocess.run([sys.executable, str(TOOLS / name), *map(str, args)], check=True, env=env)


def fresh(path):
    shutil.rmtree(path, ignore_errors=True)
    Path(path).mkdir(parents=True, exist_ok=True)


def write(path, text):
    Path(path).write_text(text, encoding="utf-8", newline="\n")


def guest_bytes(address, count):
    """count bytes of the EBOOT as loaded at a guest address"""
    d = EBOOT.read_bytes()
    ph = struct.unpack_from(">Q", d, 0x20)[0]
    for i in range(struct.unpack_from(">H", d, 0x38)[0]):
        kind, _, offset, va, _, filesz, _, _ = struct.unpack_from(">IIQQQQQQ", d, ph + i * 56)
        if kind == 1 and va <= address < va + filesz:
            data = d[offset + address - va:][:count]
            if len(data) == count:
                return data
    raise SystemExit(f"0x{address:X} isn't in {EBOOT}: is it BCES00141's, disc v02.00?")


# the disc's own EBOOT (BCES00141, v02.00) at two of the places the port hooks: the lifted code is patched there,
# so any other EBOOT fails halfway thru the lift w/ "not in exactly one lifted file". The 1.30 update's EBOOT (what
# RPCS3 runs once the update's installed, in dev_hdd0/game/BCES00141/USRDIR) has other code at both
DISC_CODE = {0x145654: "83ba00042f9d0000", 0x23078: "7c6c42e6485f596d"}
UPDATE_130_CODE = {0x145654: "8069002848480401", 0x23078: "7c0802a6fbe10088"}


def eboot_problem():
    """None when game/EBOOT.elf is the 1.30 update's one, else what it is, for the player"""
    def code(address):
        try:
            return guest_bytes(address, 8).hex()
        except SystemExit:
            return None
    if all(code(a) == want for a, want in UPDATE_130_CODE.items()):
        return None
    if all(code(a) == want for a, want in DISC_CODE.items()):
        return ("this EBOOT.elf is from the disc. The PS5 version is made from the game's free 1.30 update: install that in "
                "RPCS3, decrypt dev_hdd0/game/BCES00141/USRDIR/EBOOT.BIN (Utilities > Decrypt PS3 Binaries) and pick that one.")
    return ("this EBOOT.elf isn't from the European game's 1.30 update (BCES00141): the PS5 version is made from that one only.")


def fingerprint(data):
    """FNV-1a, how the runtime tells SPU programs apart"""
    h = 1469598103934665603
    for x in data:
        h = ((h ^ x) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    return f"0x{h:016X}ULL"


def lift_ppu(nids=True):
    Path("analysis").mkdir(exist_ok=True)
    tool("ppu_loader.py", EBOOT, "-o", "analysis/")
    tool("gen_imports.py", EBOOT, "-o", "analysis/imports.json")
    tool("find_functions.py", EBOOT, "--seed-json", "analysis/EBOOT.functions.json",
         "--output", "analysis/functions.json")
    fresh("src/recomp")
    fresh("src/gen")
    tool("ppu_lifter.py", EBOOT, "--functions", "analysis/functions.json",
         "--hle-stubs", "analysis/imports.json", "--code-end", CODE_END, "--chunks", "48",
         "-o", "src/recomp")
    if nids:    # the app's half of the build; the player's PC tool only makes the game's
        tool("gen_hle_nids.py", "--all", "--out", "src/gen/ppu_hle_nids.cpp")
    subprocess.run([sys.executable, "tools/add_fn_trace.py", "src/recomp"], check=True)
    subprocess.run([sys.executable, "tools/ppu_fast.py", "src/recomp"], check=True)
    hook_frames_130()
    hook_cheats_130()
    hook_stickers_130()
    hook_smoke_130()
    hook_fonts_130()
    hook_options_130()


def patch_lifted(anchor, text, after=True, until=None):
    """add `text` at `anchor`, which has to be in exactly one place in the lifted game"""
    found = [p for p in sorted(Path("src/recomp").glob("ppu_recomp_*.cpp"))
             if anchor in p.read_text(encoding="utf-8")]
    if len(found) != 1:
        raise SystemExit(f"not in exactly one lifted file: {anchor.strip()[:60]}")
    code = found[0].read_text(encoding="utf-8")
    if code.count(anchor) != 1:
        raise SystemExit(f"in the lifted code more than once: {anchor.strip()[:60]}")
    if text in code:
        return
    at = code.index(anchor) + len(anchor)
    if until:
        at = code.index(until, at)
    include = '#include "ppu_recomp.h"\n'
    code = code[:at] + text + code[at:]
    if '#include "../port/hooks.h"' not in code:
        code = code.replace(include, include + '#include "../port/hooks.h"\n', 1)
    write(found[0], code)


def hook_frames():
    """the frame's length and the wait at its end: src/port/frame_step.c"""
    # func_00145158, where every way of choosing the step meets
    patch_lifted("\nloc_00145654:\n",
                 "        LBP_HOOK_STEP(ctx->gpr[18] + 0x18BC);\n")
    # func_00021E50: fpr13 is the time left of the step at [gpr9]; below zero skips its own wait
    patch_lifted("\nloc_00023078:\n",
                 "        LBP_HOOK_FRAME_END(ctx->gpr[9]);\n",
                 until="        { double a = ctx->fpr[13]; double b = ctx->fpr[29];")
    # func_00458048, which every picture shown goes through: the opening film has a loop of its own
    patch_lifted("\nvoid func_00458048(ppu_context* ctx) { PPU_FN_ENTER(ctx, 0x00458048u);\n",
                 "        lbp_before_flip();\n")


def hook_frames_130():
    """1.30: the wait at a frame's end, src/port/frame_step.c. func_0037A86C waits
    for the frame's flip (GetFlipStatus, then ResetFlipStatus); the next frame
    starts on the beat after it."""
    patch_lifted("ctx->lr = 0x0037A8C8; func_0074849C(ctx); DRAIN_TRAMPOLINE(ctx);\n",
                 "        LBP_HOOK_FRAME_END_130();\n")


def hook_stickers_130():
    """1.30: the sticker sheet's table is copied to the RSX's memory by a transfer (func_001AE5FC) and then
    rewritten for the next frame at once; the transfer gets the bytes it was written for"""
    patch_lifted("ctx->lr = 0x001AE750; func_0054ABC8(ctx); DRAIN_TRAMPOLINE(ctx);\n",
                 "        cellGcm_keep_transfer_source(vm_read32(ctx->gpr[28] + 0x0));\n")


def hook_fonts_130():
    """1.30: a font can be asked for a letter while another thread still loads it. Its letter table is then at
    address 0, all zeros, and the search (func_000A881C) goes round in it forever: a rare freeze at the start.
    Such a font has no letters yet, so the next one is tried"""
    patch_lifted("        ctx->gpr[3] = vm_read32(ctx->gpr[31] + 0x29C);\n",
                 "        if (!(uint32_t)ctx->gpr[3]) goto loc_000A895C;\n")


def hook_smoke_130():
    """1.30: a step of the smoke waits for the one before it, src/port/job_wait.cpp"""
    patch_lifted("\nvoid func_00382E7C(ppu_context* ctx) { PPU_FN_ENTER(ctx, 0x00382E7Cu);\n", "        lbp_smoke_wait(ctx);\n")


def hook_cheats_130():
    """1.30: the menu's cheats, src/port/cheats.cpp (LBP_V130)"""
    def entry(fn, text):
        patch_lifted(f"\nvoid func_{fn}(ppu_context* ctx) {{ PPU_FN_ENTER(ctx, 0x{fn}u);\n", text)
    entry("00072720", "        lbp_creature(ctx);\n")              # a character, each frame
    entry("000679C4", "        if (lbp_refuse_state(ctx)) return;\n")   # a character's state changes
    entry("0064CF94", "        lbp_limits(ctx);\n")           # the level limits are read or written: r4
    entry("001704A8", "        lbp_camera(ctx);\n")           # the view is set: vr2 from, vr3 to
    entry("0016FD34", "        lbp_lookat(ctx);\n")           # a look-at matrix into r3 from vr2 to vr3
    # func_0006BB6C reads a checkpoint's lives; none left (0) is the game's own "unlimited"
    patch_lifted("ctx->lr = 0x0006BBF0; func_00085DD4(ctx); DRAIN_TRAMPOLINE(ctx);\n",
                 "        lbp_lives_130(ctx);\n",
                 until="        ctx->gpr[0] = ctx->gpr[9] + (int64_t)(-1);")


def hook_options_130():
    """1.30: the menu's "Lighter score bubbles" and "No blur" leave these out"""
    patch_lifted("\nvoid func_0017CEF0(ppu_context* ctx) { PPU_FN_ENTER(ctx, 0x0017CEF0u);\n",
                 "    if (lbp_setting(LBP_NO_BUBBLE_FX)) return;\n")
    patch_lifted("        ctx->gpr[5] = (int64_t)(int32_t)(1);\n        ctx->lr = 0x0019C978; func_001915D0(ctx);",
                 "", after=True)
    # the call itself, so that the switch goes round it
    for p in sorted(Path("src/recomp").glob("ppu_recomp_*.cpp")):
        code = p.read_text(encoding="utf-8")
        call = "        ctx->lr = 0x0019C978; func_001915D0(ctx); DRAIN_TRAMPOLINE(ctx);\n"
        if call in code:
            write(p, code.replace(call, "        if (!lbp_setting(LBP_NO_BLUR)) { " + call.strip() + " }\n"))


def hook_cheats():
    """the menu's cheats: src/port/cheats.cpp"""
    def entry(fn, text):
        patch_lifted(f"\nvoid func_{fn}(ppu_context* ctx) {{ PPU_FN_ENTER(ctx, 0x{fn}u);\n", text)
    entry("000952F0", "        lbp_creature(ctx);\n")
    entry("00092780", "        if (lbp_refuse_state(ctx)) return;\n")
    entry("002746A8", "        if (lbp_switch(ctx)) return;\n")
    entry("007A3DA0", "        lbp_limits(ctx);\n")   # the level limits are read or written: r4
    entry("001BA320", "        lbp_camera(ctx);\n")   # the view is set: vr2 from, vr3 to
    entry("00214AB0", "        lbp_lookat(ctx);\n")   # a look-at matrix from vr2 to vr3
    patch_lifted("ctx->lr = 0x000B7FEC; func_00032518(ctx); DRAIN_TRAMPOLINE(ctx);\n",
                 "        lbp_checkpoint(ctx);\n")
    patch_lifted("\nloc_00487770:\n", "        lbp_mixer_volume(ctx);\n",
                 until="        ctx->lr = 0x00487780;")


def lift_spu():
    Path("analysis").mkdir(exist_ok=True)
    fresh("src/spu_gen")

    # ---- SPU ELFs in the EBOOT (FMOD, Bink, voice DSPs) ---------------------
    shutil.rmtree("analysis/spu", ignore_errors=True)
    tool("extract_spu_images.py", EBOOT, "--out", "analysis/spu")
    tool("build_spu_workloads.py", "--images", "analysis/spu", "--lifted", "src/spu_gen",
         "--out", "src/spu_gen/spu_workloads.c", "--register-fn", "lbp_spu_register_all",
         "--constructor", "--title", "lbp", "--return-entries", "ALL")

    # ---- FMOD's codec and DSP plugins ----------------------------------------
    # SPU ELFs too, but FMOD copies one out of the EBOOT to wherever its heap has
    # room and calls it there. The code finds its own address and is never
    # patched, so one lift serves every place it lands.
    externs, calls = [], []
    for elf in sorted(Path("analysis/spu").glob("*.elf")):
        d = elf.read_bytes()
        phoff = struct.unpack_from(">I", d, 0x1C)[0]
        kind, offset, va, _, filesz = struct.unpack_from(">IIIII", d, phoff)
        if kind != 1 or va != 0x80:     # the programs of their own start at 0x3000
            continue
        index, name = int(elf.name[4:8]), f"plug_{elf.name[4:8]}"
        # extract_spu_images.py names an image by its place in the file
        source = int(elf.stem[-8:], 16) + 0x10000 + offset
        assert guest_bytes(source, filesz) == d[offset:offset + filesz]
        tool("spu_lifter.py", "--auto-functions", elf, "--reloc", "--return-entries",
             "--symbol-prefix", f"{name}_", "-o", f"src/spu_gen/{name}")
        externs.append(f"extern void {name}_spu_recomp_register(void);\n")
        calls.append(f"    spu_begin_image({400 + index}); {name}_spu_recomp_register();\n"
                     f"    spu_overlay_register_region_reloc(0x{source:X}u, 0x{filesz:X}u, "
                     f"0x{va:X}u, {400 + index});\n")
    write("src/spu_gen/plug_register.c",
          "/* GENERATED by tools/relift.py: FMOD's plugins, lifted to run wherever they are copied. */\n"
          "#include <stdint.h>\n"
          "extern void spu_begin_image(int image_id);\n"
          "extern void spu_overlay_register_region_reloc(uint32_t ea, uint32_t span, uint32_t canon, int image_id);\n"
          + "".join(externs) +
          "__attribute__((constructor)) static void lbp_plug_register(void)\n{\n" +
          "".join(calls) + "    spu_begin_image(0);\n}\n")

    # ---- WWS job-manager SPURS policy module: a raw blob, resident at LS 0xA00
    pm = guest_bytes(0x848700, 11520)
    Path("analysis/pm_wws.bin").write_bytes(pm)
    tool("find_spu_functions.py", "analysis/pm_wws.bin", "--raw", "--base", "0xA00",
         "--out", "analysis/pm_wws_funcs.json")
    Path("src/spu_gen/pm_wws").mkdir(parents=True, exist_ok=True)
    tool("spu_lifter.py", "analysis/pm_wws.bin", "--base", "0xA00",
         "--functions", "analysis/pm_wws_funcs.json", "--symbol-prefix", "pm_wws_",
         "-o", "src/spu_gen/pm_wws")
    write("src/spu_gen/pm_register.c", f"""\
/* GENERATED by tools/relift.py: the lifted WWS job-manager policy module. */
#include "spu_workload.h"
extern void spu_begin_image(int image_id);
extern void pm_wws_spu_func_00000A00(spu_context*);
extern void pm_wws_spu_recomp_register(void);
__attribute__((constructor)) static void lbp_pm_register(void)
{{
    spu_begin_image(100);
    pm_wws_spu_recomp_register();
    spu_workload_register_img({fingerprint(pm)}, pm_wws_spu_func_00000A00, 100, "pm_wws");
    spu_begin_image(0);
}}
""")

    # ---- WWS job modules, compressed inside data.sdat -----------------------
    fresh("analysis/jobmods")
    tool("extract_jobmods.py", "--usrdir", "disc/PS3_GAME/USRDIR", "--out", "analysis/jobmods")
    if not any(Path("analysis/jobmods").glob("jobmod_*.bin")):
        sdat = Path("disc/PS3_GAME/USRDIR/data.sdat")
        why = (f"{sdat} is missing" if not sdat.exists() else
               f"{sdat} is {sdat.stat().st_size:,} bytes (the disc's is 884,400) and holds no job code")
        sys.exit(f"\nThe game's SPU job code comes from your disc's data.sdat, but {why}.\n"
                 "The extracted disc looks incomplete or damaged. Delete the 'disc' folder (or link) and run the\n"
                 "build again to extract it from your .iso, or pick a full extracted copy of the disc.")
    # half of them come with the update. Without those the game runs, but its jobs are interpreted, ten times slower
    found = len(list(Path("analysis/jobmods").glob("jobmod_*.bin")))
    if found < 89:
        sys.exit(f"\nOnly {found} of the game's 89 SPU job programs were found: patch.sdat of the 1.30 update (in dev_hdd0/game/\n"
                 "BCES00141/USRDIR) is missing or damaged. Install the update again in RPCS3.")
    tool("lift_jobmods.py", "--jobmods", "analysis/jobmods", "--out", "src/spu_gen/jobmods",
         "--register", "src/spu_gen/jobmods_register.c")

    # ---- Raw SPURS job binaries embedded in the EBOOT (not ELFs, so the image
    # scanner misses them). Loaded at LS 0 and entered there. ----------------
    #   0x91D380, 175744 bytes: the voice-chat codec job (cellSpursJobMain2).
    externs, calls = [], []
    for image, (address, count) in enumerate([(0x7BD900, 190752)], 300):
        name = f"job_{address:X}"
        data = guest_bytes(address, count)
        Path(f"analysis/{name}.bin").write_bytes(data)
        tool("find_spu_functions.py", f"analysis/{name}.bin", "--raw", "--base", "0",
             "--out", f"analysis/{name}_funcs.json")
        Path(f"src/spu_gen/{name}").mkdir(parents=True, exist_ok=True)
        tool("spu_lifter.py", f"analysis/{name}.bin", "--base", "0", "--return-entries",
             "--functions", f"analysis/{name}_funcs.json", "--symbol-prefix", f"{name}_",
             "-o", f"src/spu_gen/{name}")
        externs.append(f"extern void {name}_spu_func_00000000(spu_context*); "
                       f"extern void {name}_spu_recomp_register(void);\n")
        calls.append(f"    spu_begin_image({image}); {name}_spu_recomp_register();\n"
                     f"    spu_workload_register_img({fingerprint(data)}, "
                     f"{name}_spu_func_00000000, {image}, \"{name}\");\n")
    write("src/spu_gen/spu_jobs.c",
          "/* GENERATED by tools/relift.py: raw SPURS job binaries from the EBOOT. */\n"
          "#include \"spu_workload.h\"\n"
          "extern void spu_begin_image(int image_id);\n" + "".join(externs) +
          "__attribute__((constructor)) static void lbp_spu_jobs_register(void)\n{\n" +
          "".join(calls) + "    spu_begin_image(0);\n}\n")


def main():
    os.chdir(ROOT)
    what = sys.argv[1:] or ["ppu", "spu"]
    player = what == ["game"]
    if player:
        what = ["ppu", "spu"]
    if what == ["cheats"]:
        return hook_cheats()
    if what == ["check"]:
        # the one-click build asks this before lifting: code 3 and the reason when it's the wrong EBOOT
        problem = eboot_problem() if EBOOT.is_file() and EBOOT.read_bytes()[:4] == b"\x7fELF" else f"{EBOOT} isn't a decrypted EBOOT"
        if problem:
            print(problem)
            raise SystemExit(3)
        return print(f"{EBOOT}: the 1.30 update's code, good")
    # the 1.30 update's code has its hooks in other places: "ppu" first, then these two
    if what == ["hooks130"]:
        return hook_frames_130()
    if what == ["stickers130"]:
        return hook_stickers_130()
    if what == ["smoke130"]:
        return hook_smoke_130()
    if what == ["cheats130"]:
        return hook_cheats_130()
    if set(what) - {"ppu", "spu"}:
        raise SystemExit(__doc__)
    if not EBOOT.is_file():
        raise SystemExit(f"{EBOOT} is missing: the decrypted EBOOT from your own disc goes there (see README)")
    if EBOOT.read_bytes()[:4] != b"\x7fELF":
        raise SystemExit(f"{EBOOT} isn't decrypted (an ELF is needed, not an EBOOT.BIN)")
    if "spu" in what and not Path("disc/PS3_GAME/USRDIR").is_dir():
        raise SystemExit("disc/PS3_GAME/USRDIR is missing: run tools/extract_iso.py first (see README)")
    if "ppu" in what:
        if problem := eboot_problem():
            raise SystemExit(problem)
        lift_ppu(nids=not player)
    if "spu" in what:
        lift_spu()


if __name__ == "__main__":
    main()
