#!/usr/bin/env python3
"""Run the port, on any system.

    python tools/run.py                        play
    python tools/run.py auto <seconds> <log> [VAR=value ...]
                                               run for <seconds> with the output
                                               in <log>, skipping the intro movie

The disc stays read-only: guest writes (/dev_hdd0 install data, /dev_hdd1
cache, saves) land in hdd/, which sees the disc through a link."""
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WINDOWS = os.name == "nt"
GAME = ROOT / "build" / ("LittleBigRecomp.exe" if WINDOWS else "LittleBigRecomp")
EBOOT = ROOT / "game" / "EBOOT.elf"


def link_disc():
    disc = ROOT / "disc" / "PS3_GAME"
    link = ROOT / "hdd" / "PS3_GAME"
    link.parent.mkdir(exist_ok=True)
    if link.exists():
        return
    if not disc.is_dir():
        raise SystemExit("disc/PS3_GAME is missing: run tools/extract_iso.py first (see README)")
    if WINDOWS:
        # a symbolic link needs administrator rights there, a junction doesn't
        import _winapi
        _winapi.CreateJunction(str(disc), str(link))
    else:
        link.symlink_to(disc)


def dev_flash():
    """the system files RPCS3 unpacked from the console's official update"""
    home = Path.home()
    places = [ROOT / "dev_flash"]
    if WINDOWS:
        for folder in (home / "Downloads", home / "Desktop", home / "Documents", Path("C:/")):
            places += sorted(folder.glob("rpcs3*/dev_flash"), reverse=True)
    elif sys.platform == "darwin":
        places.append(home / "Library/Application Support/rpcs3/dev_flash")
    else:
        places.append(home / ".config/rpcs3/dev_flash")
    return next((p for p in places if p.is_dir()), None)


def environment():
    env = dict(os.environ)
    env.setdefault("PS3_VFS_ROOT", str(ROOT / "hdd"))
    if "PS3_DEV_FLASH" not in env:
        flash = dev_flash()
        if flash:
            env["PS3_DEV_FLASH"] = str(flash)
        else:
            print("No dev_flash found: install the PS3 firmware in RPCS3, or set PS3_DEV_FLASH.",
                  file=sys.stderr)
    # FMOD relocates its codec/DSP plugins into local store at run time; no
    # static lift can exist for those addresses, so the SPU interpreter runs them.
    env.setdefault("SPU_INTERP_UNLIFTED", "1")
    # LBP runs even single-player as a local network session over loopback
    # sockets; the offline libnet model leaves those calls unanswered.
    env.setdefault("PS3_NET_SOCKETS", "1")
    # The frame limiter keeps time in float32: counted from the computer's own
    # start, a few days of uptime make it stutter. A console is freshly on.
    env.setdefault("PS3_CLOCK_BOOT_S", "30")
    if WINDOWS:
        # Vulkan runs the title's own shaders on the draw engine the Mac version
        # uses; PS3RECOMP_RSX_BACKEND=d3d12 picks the Direct3D 12 one instead.
        if env.get("PS3RECOMP_RSX_BACKEND") == "d3d12":
            env.setdefault("RSX_LIVE_DRAW", "1")
        for name in ("PS3RECOMP_VK_GUEST_PROGRAMS", "PS3RECOMP_VK_WINDOW",
                     "PS3RECOMP_VK_DIRECT_PRESENT", "VK_DRAW_BATCH"):
            env.setdefault(name, "1")
    return env


def auto(seconds, log, settings):
    """the game for <seconds>, pressing CROSS a few times once the intro movie is open"""
    run = ROOT / "run"
    run.mkdir(exist_ok=True)
    pad = run / "pad.txt"
    pad.write_text("")
    env = environment()
    env["PAD_FILE"] = str(pad)
    env.update(s.split("=", 1) for s in settings)
    end = time.monotonic() + float(seconds)
    with open(log, "wb") as out:
        game = subprocess.Popen([str(GAME), str(EBOOT)], cwd=ROOT, env=env,
                                stdin=subprocess.DEVNULL, stdout=out, stderr=subprocess.STDOUT)
        try:
            presses, press_at, tail, seen = 6, None, b"", 0
            while game.poll() is None and time.monotonic() < end:
                time.sleep(0.5)
                if press_at is None:
                    with open(log, "rb") as f:
                        f.seek(seen)
                        new = f.read()
                    seen += len(new)
                    if b"lbpintro.bik" in tail + new:
                        press_at = time.monotonic() + 4
                    tail = new[-32:]
                elif presses and time.monotonic() >= press_at:
                    pad.write_text("0x4000")
                    presses -= 1
                    press_at += 4
        finally:
            stopped = game.poll()
            if stopped is None:
                game.kill()
                game.wait()
    if stopped is None:
        print(f"ran for {seconds} s")
        return 0
    print(f"stopped by itself with code {stopped} (0x{stopped & 0xFFFFFFFF:X}): see {log}")
    return 1


def main():
    args = sys.argv[1:]
    if args[:1] == ["auto"] and (len(args) < 3 or any("=" not in a for a in args[3:])) \
            or args[:1] in (["-h"], ["--help"]):
        raise SystemExit(__doc__)
    if not GAME.is_file():
        raise SystemExit(f"{GAME.relative_to(ROOT)} is missing: build it first (see README)")
    if not EBOOT.is_file():
        raise SystemExit("game/EBOOT.elf is missing (see README)")
    link_disc()
    if args[:1] == ["auto"]:
        return auto(args[1], Path(args[2]).absolute(), args[3:])
    return subprocess.call([str(GAME), str(EBOOT), *args], cwd=ROOT, env=environment())


if __name__ == "__main__":
    sys.exit(main())
