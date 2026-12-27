# LittleBigPlanet on a PS5

This folder holds the parts that let the PC port run as a homebrew app on a jailbroken PS5. The game's code is the
same code the PC build uses. It is built for the PS5's processor and draws with Vulkan, through the RADV driver
that the [PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan) toolchain brings to homebrew.

**To play, you don't need any of this:** download the finished app and its one-click PC tool from
[littlebigplanet-ps5](https://github.com/meandmydawgcoco-collab/littlebigplanet-ps5).

**Bring your own game.** Nothing from the game is here and nothing from it may be uploaded. That means no disc
files, no EBOOT, no generated C code and no lbp.ps5.prx. You make all of those yourself from your own copy of the game.

## What is in this folder

| File | What it does |
| --- | --- |
| `lbp_entry.c` | The app's start. It points the PS3's drives at the app's folders, keeps a log (`lbp-ps5-log.txt`), and implements the menu's Quit and Restart. |
| `sdl_ps5.c`, `sdl/` | A small stand-in for the parts of SDL2 the runtime uses. The DualSense is read through `scePad` (with rumble), sound goes out through `sceAudioOut`, and the picture goes straight to the TV through Vulkan's `VK_KHR_display`. |
| `menu_ps5.h`, `menu_ps5_draw.inc`, `menu_ps5_run.inc` | The PC port's settings menu (`src/port/menu.c`) on the PS5. It has the same tabs, settings and community levels. It is drawn over the game by the Vulkan backend, with DualSense button pictures. |
| `menu_font.h`, `tools/make_font.py` | The menu's letters: Ubuntu Light, with Hack for anything Ubuntu lacks. Both licences are beside them. |
| `emutls_fast.c` | Quicker thread variables, and stacks for the game's threads out of the PS5's big memory pool. |
| `community_ps5.h` | Lets community levels work on the PS5: its files, SHA-1, and HTTPS downloads from archive.org through the PS5's own `libSceHttp`, which checks certificates. |
| `ps5_compat.h` | The few POSIX parts that the PS5's FreeBSD libc lacks. |
| `split.h`, `split_app.c`, `split_module.c`, `gen_slots.py`, `port-names.txt`, `library.ld` | Keep the game's code out of the app. It is a file of its own, `lbp.ps5.prx`, which each player makes on their own PC. The app loads it at start and the two exchange the addresses they need. |
| `maker/` | The PC tool that makes that file, and the whole app folder, from the player's own disc and update. |
| `app/` | The scripts that build the app (`eboot.bin`). |
| `cmake/SDL2Config.cmake` | Makes the build use the SDL stand-in. |

## The menu on a PS5

Press **touch pad + Options** together to open or close it. This is the same as View + Menu on a PC pad.

| Button | Does |
| --- | --- |
| D-pad or left stick | Moves (hold to repeat) |
| Cross | Chooses or changes |
| Circle | Goes back or closes |
| Square | Puts a setting back to its default |
| Triangle | Searches community levels |
| L1 / R1 | Switches tabs |

Every setting from the PC menu is there, except for these:
- **Full screen.** The PS5 always is.
- **Pause and mute in the background.** A PS5 app is never in the background while it is played.
- **Unlock all items.** It runs a Java tool on the PC. Turn it on there, then copy the save across.

There is no **Switch game version** either: this app is the 1.30 one. Save backups go into the app's own folder (`backups/`).

## Building

**The app** (`eboot.bin`, nothing of the game in it). You need WSL (Ubuntu) with clang and Ninja, the
[PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan) toolchain built in `~/ps5vk/PS5_Vulkan`, and glslang 16.2.0 built
with its `prospero-cmake`.

1. Copy `ps5/maker/relift.py` over `tools/relift.py` in a checkout of its own, put your 1.30 `EBOOT.elf` in `game/`, and run
   `python tools/relift.py ppu`. The app needs two of the files it makes: the list of system calls and one header.
2. `bash ps5/app/compile.sh <that checkout> configure`
3. `bash ps5/app/link.sh <out>`

**The PC tool.** In Git Bash, with MinGW's gcc, Rust and Python 3.13: `bash ps5/maker/build.sh <out>`. It makes the
download: `Make-LittleBigPlanet-PS5.exe` and its `files` folder.

The app is called "LittleBigPlanet (PS5 port)", with title ID PPSA93181. 

## Files on the PS5

These are all in `/data/homebrew/PPSA93181/`:

- `eboot.bin`: the app.
- `lbp.ps5.prx`: the game's code, made on your own PC. Never share it.
- `game/EBOOT.elf`: your decrypted EBOOT, from the 1.30 update.
- `hdd/PS3_GAME`: your disc.
- `hdd/game` and `hdd/home`: the update and your save.
- `dev_flash/`: the PS3 system files.
- `settings.ini`: the menu's settings.
- `levels/list130.tsv`: the community level list.
- `levels/files`: levels you have downloaded.
- `lbp-ps5-log.txt`, `lbp-ps5-stdout.txt` and `lbp-ps5-stderr.txt`: what the app logged, for finding problems.
- `lbp-env.txt` (optional): extra `NAME=value` settings that are read at start.
