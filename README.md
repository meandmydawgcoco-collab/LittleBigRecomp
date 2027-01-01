# LittleBigRecomp

> [!WARNING]
> **NEVER run random, untrusted PowerShell scripts from strangers.** Not from issues, comments, Discord or videos.
> A command like `iex (irm ...)` downloads and runs a program from someone else's site, and can take over your PC.
> This project never asks you to paste one: the only PowerShell it uses is in its own files and releases.
> If a comment tells you to run one, don't, and report it.

A static recompilation of **LittleBigPlanet** (PS3, BCES00141, disc v02.00) to a
native macOS arm64 or Windows x86_64 executable. The game's PowerPC code is lifted to C++ ahead of
time, and so is every SPU program it runs (FMOD, Bink, the WWS physics/job
manager policy module and its 43 job modules, a voice-codec job). Everything is
linked against the [ps3recomp](https://github.com/sp00nznet/ps3recomp) runtime,
a git submodule in `ps3recomp/`: the `windows-v021` branch of
[this fork of it](https://github.com/meandmydawgcoco-collab/ps3recomp), upstream's 0.21 (MIT) plus
the fixes this port needed. benjidotsh's Mac version uses the `lbp` branch of
[benjidotsh/ps3recomp](https://github.com/benjidotsh/ps3recomp) instead. Clone with
`git clone --recursive`, or run `git submodule update --init`. Rendering goes through Metal
on macOS and Vulkan on Windows (Direct3D 12 without the Vulkan SDK), on the same
draw engine.

No game code, assets, keys or game-derived output are in this repository.

## One click on Windows

Download **`LittleBigPlanet-OneClick-Windows.zip`** from the
[latest release](https://github.com/meandmydawgcoco-collab/LittleBigRecomp/releases/latest), unzip it
and double-click **`Build LittleBigPlanet.exe`**. **Have these three ready**, they are your own and nothing here
downloads or decrypts them:

- your **LittleBigPlanet disc**, the European one (BCES00141), **version 02.00**: an `.iso`, or a folder with `PS3_GAME` in it,
- that disc's **`EBOOT.elf`**: its `EBOOT.BIN`, decrypted (not the one from the 1.30 update),
- the **PS3 firmware**, installed once in [RPCS3](https://rpcs3.net) (File > Install Firmware).

It asks for them first and checks each one: a wrong pick says what's wrong and asks again. After that it can run alone:

1. it lists any free build tools you're missing (Git, Python, Visual Studio Build Tools, LLVM, the
   Vulkan SDK) and installs them with winget if you say yes,
2. downloads this source into `C:\LittleBigPlanet-PC` (or the folder you typed),
3. builds the game (about 10 minutes the first time), and puts **Play LittleBigPlanet** on your desktop.

If it stops, run it again: what's done already is kept.

## Status

Boots on an Apple-silicon Mac through the first-boot save creation, the
"Important Information" notice, the logos and intro movie (Bink, decoded by the
recompiled SPU code), and loads **the first level, the Introduction**, where the
game is live: it renders the level and answers the pad (START opens the
in-level pause menu).

Known limits: an occasional frame flashes a bright wedge, and depth/stencil
clears ignore the scissor. In-level the game holds
its 30 fps target. FMOD's runtime-relocated DSP plugins run through the SPU
interpreter.

**Windows:** runs from the Pod through the story map into levels, at the console's speed, with
a settings menu (also for the language of the text and of the voices: Japanese, Korean and
Traditional Chinese are on the European disc too). Its Levels page downloads and plays community levels from 2008, one at a time: run
**Get Community Levels.exe** once (beside Play LittleBigPlanet) to get their list ([docs/LEVELS.md](docs/LEVELS.md)). First Steps has been played from start to scoreboard, its prizes and the next
level's unlocking saved and loaded again; Get a Grip and The Meerkat Kingdom load and play. Most
later levels, create mode, online play and a second player are untested. What works, what
doesn't, how it was made and what was learned: **[docs/WINDOWS.md](docs/WINDOWS.md)**.

This is a fork of [benjidotsh/LittleBigRecomp](https://github.com/benjidotsh/LittleBigRecomp),
which did the port itself, on the Mac. The fork adds Windows, the speed work, the menu and
the cheats (`src/port`, `src/launcher`).

## Building on Windows

Needs [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/)
(the C++ workload), [LLVM](https://releases.llvm.org) (for clang-cl), CMake, Ninja
and Python 3.10+ with `pip install -r ps3recomp/requirements.txt`, and the
[Vulkan SDK](https://vulkan.lunarg.com) for the better renderer. In a command
prompt in this folder:

1. Dump **your own disc** and put it in place. `game\EBOOT.elf` is the disc's
   `EBOOT.BIN` decrypted with your own console's or emulator's files:

   ```bat
   python tools\extract_iso.py "C:\path\to\your\dump.iso" disc
   mkdir game
   copy "C:\path\to\EBOOT.elf" game\EBOOT.elf
   ```

2. Lift and build. `tools\build.bat` finds Visual Studio and clang-cl itself:

   ```bat
   python tools\relift.py
   tools\build.bat
   ```

3. Run. The PS3 firmware files come from an RPCS3 that has it installed, found in
   Downloads, Desktop, Documents or `C:\`; otherwise set `PS3_DEV_FLASH`:

   ```bat
   python tools\run.py
   python tools\run.py auto 120 boot.log PS3RECOMP_VK_DUMP=frame.ppm PS3RECOMP_VK_DUMP_EVERY=120
   ```

   The second one runs for 120 seconds, skips the intro movie and
   writes every 120th frame over `frame.ppm`. `PS3RECOMP_RSX_BACKEND=d3d12` picks
   the Direct3D 12 renderer.

4. Optional, about a quarter faster: a build from counts of a real run, described in
   [docs/WINDOWS.md](docs/WINDOWS.md#a-faster-build).

## Building on macOS

For a Mac, [benjidotsh's original](https://github.com/benjidotsh/LittleBigRecomp) is the one to use:
this fork's newer runtime hasn't been tried there. The steps are the same.

Needs Xcode clang, CMake, Ninja, Python 3.10+ with `pip install -r ps3recomp/requirements.txt`,
and SDL2 (`brew install sdl2`).

1. Extract the disc ISO and put the decrypted EBOOT in place:

   ```sh
   python3 tools/extract_iso.py "/path/to/LittleBigPlanet.iso" disc
   mkdir -p game && cp /path/to/decrypted/EBOOT.elf game/EBOOT.elf
   ```

   Use a fresh extraction: a pre-extracted copy this port was first tried on
   had 73 corrupt files (among them `output/blurayguids.map`, which breaks
   resource loading).

2. Lift and build:

   ```sh
   PYTHON=/path/to/python3 tools/relift.sh      # PPU + SPU lift, NID table
   cmake -S . -B build -G Ninja && cmake --build build
   ```

3. Run:

   ```sh
   ./run.sh
   ```

   Guest writes (HDD install data, cache, saves) go to `hdd/`; the disc copy
   stays read-only. `PAD_FILE=<file>` drives the pad from a file (write a
   button mask such as `0x4000` for CROSS, `0x0008` for START);
   `tools/autorun.sh <seconds> <log>` runs headless-style and skips the
   intro movie.

## Debugging aids added by this port

- `FN_PROBE=<addr,...>` logs entry/return of guest functions;
  `FN_PROBE_REGS=1` adds all GPRs. `FN_TRACE_AT=<s>` / `FN_TRACE_EXIT=1` write
  each thread's last 64K function entries. `FN_DUMP_AT=<fn>[:n]` /
  `FN_DUMP_SEC=<s>` dump guest memory for `tools/memrd.py`.
- `SPURS_KTRACE=1`, `SPU_TAGSTUCK=1`, `SPU_SNTRACE=1`, `RSX_TEX_LOG/RSX_TEX_DUMP`,
  `RSX_ZSAMPLE_LOG`, `PS3RECOMP_METAL_FRAME_DUMP=dir/f%05u.ppm` (every 120th
  present; `PS3RECOMP_METAL_FRAME_DUMP_FROM=<n>` and `_EVERY=<n>` pick the
  first one kept and the stride, e.g. `_EVERY=1` for consecutive frames).
- `AUDIO_WAV=<file>` writes the final mix as raw f32le stereo 48 kHz;
  `AUDIO_UNDERRUN=1` logs each time the host audio queue ran dry.
- `tools/ppcdis.py`, `tools/fnstrings.py`, `tools/peek.sh` (tile frame dumps).

## Request a feature

Is there something you'd like to see? [Open an issue](https://github.com/meandmydawgcoco-collab/LittleBigRecomp/issues/new) and describe it. Feature requests are shared across all of these game ports, and we'll try to add them to every game, not just this one.
