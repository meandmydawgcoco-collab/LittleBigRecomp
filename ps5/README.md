# LittleBigPlanet on a PS5

This folder holds the parts that let the PC port run as a homebrew app on a jailbroken PS5. The game's code is the
same code the PC build uses. It is built for the PS5's processor and draws with Vulkan, through the RADV driver
that the [PS5_Vulkan](https://github.com/mihawk-99/PS5_Vulkan) toolchain brings to homebrew.

**Bring your own game.** Nothing from the game is here and nothing from it may be uploaded. That means no disc
files, no EBOOT, no generated C code and no built eboot.bin. You make all of those yourself from your own copy of
the game, as described in the main README.

## What is in this folder

| File | What it does |
| --- | --- |
| `lbp_entry.c` | The app's start. It points the PS3's drives at the app's folders, keeps a log (`lbp-ps5-log.txt`), and implements the menu's Quit and Restart. |
| `sdl_ps5.c`, `sdl/` | A small stand-in for the parts of SDL2 the runtime uses. The DualSense is read through `scePad` (with rumble), sound goes out through `sceAudioOut`, and the picture goes straight to the TV through Vulkan's `VK_KHR_display`. |
| `menu_ps5.h`, `menu_ps5_draw.inc`, `menu_ps5_run.inc` | The PC port's settings menu (`src/port/menu.c`) on the PS5. It has the same tabs, settings and community levels. It is drawn over the game by the Vulkan backend, with DualSense button pictures. |
| `menu_font.h`, `tools/make_font.py` | The menu's letters: Ubuntu Light, with Hack for anything Ubuntu lacks. Both licences are beside them. |
| `community_ps5.h` | Lets community levels work on the PS5: its files, SHA-1, and HTTPS downloads from archive.org through the PS5's own `libSceHttp`, which checks certificates. |
| `ps5_compat.h` | The few POSIX parts that the PS5's FreeBSD libc lacks. |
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

Two settings work differently on a PS5:
- **Version 1.01 / 1.30.** Each version is a separate app, so the menu tells you which app to open.
- **Back up the save.** Backups go into the app's own folder (`backups/`) on the PS5.

## Building

You need WSL (Ubuntu), the PS5_Vulkan toolchain (`prospero-clang`, `prospero-lld`, RADV and `ps5-native-tool`), and
a glslang 16.2.0 built for the PS5. The steps are:

1. Build the PC port once. This makes `src/recomp` and `src/spu_gen` from your own EBOOT.
2. Run `build.sh 130 configure`. It compiles the whole game for the PS5 into one archive. The first time takes a
   few hours.
3. Run `link.sh 130`. It links that archive with these files and with RADV into a signed `eboot.bin`.
4. Run `lbp-install.sh`. It sends the app, your disc, your 1.30 update and save (`hdd130`), and the PS3 system
   files (`dev_flash`, from RPCS3) to the PS5, then registers the app.

The app is called "LittleBigPlanet PC (1.30)", with title ID PPSA93181. Version 1.01 would be PPSA93180.

## Files on the PS5

These are all in `/data/homebrew/PPSA93181/`:

- `eboot.bin`: the app.
- `game/EBOOT.elf`: your decrypted EBOOT.
- `hdd/PS3_GAME`: your disc.
- `hdd/game` and `hdd/home`: the update and your save.
- `dev_flash/`: the PS3 system files.
- `settings.ini`: the menu's settings.
- `levels/list130.tsv`: the community level list.
- `levels/files`: levels you have downloaded.
- `lbp-ps5-log.txt`, `lbp-ps5-stdout.txt` and `lbp-ps5-stderr.txt`: what the app logged, for finding problems.
- `lbp-env.txt` (optional): extra `NAME=value` settings that are read at start.
