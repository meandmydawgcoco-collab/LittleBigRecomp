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
GAME = ROOT / os.environ.get("LBP_BUILD", "build") / ("LittleBigRecomp.exe" if WINDOWS else "LittleBigRecomp")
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


def flash_in(rpcs3):
    """RPCS3's dev_flash: where its own setting (config/vfs.yml) puts it, else the one in its folder"""
    for yml in (rpcs3 / "config/vfs.yml", rpcs3 / "vfs.yml"):
        try:
            lines = yml.read_text(encoding="utf-8", errors="replace").splitlines()
        except OSError:
            continue
        for line in lines:
            key, _, value = line.strip().strip("\"'").partition(":")
            if key.strip("\"'") == "/dev_flash/" and value.strip():
                value = value.strip().strip("\"'").replace("$(EmulatorDir)", str(rpcs3) + "/")
                if Path(value).is_dir():
                    return Path(value)
    return rpcs3 / "dev_flash"


def dev_flash():
    """the system files RPCS3 unpacked from the console's official update"""
    home = Path.home()
    places = [ROOT / "dev_flash"]
    if WINDOWS:
        picked = ROOT / "firmware.txt"   # the folder picked in Play LittleBigPlanet.exe
        if picked.is_file():
            places.append(flash_in(Path(picked.read_text(encoding="utf-8").strip())))
        tops = [home / "Downloads", home / "Desktop", home / "Documents"]
        # portable RPCS3 is often at the top of another drive (D:\rpcs3-...)
        tops += [Path(f"{d}:/") for d in "CDEFGHIJKLMNOPQRSTUVWXYZ" if Path(f"{d}:/").exists()]
        for folder in tops:
            places += [flash_in(r) for r in sorted(folder.glob("rpcs3*"), reverse=True) if r.is_dir()]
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
    # what the runtime itself needs is in src/port/defaults.c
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
