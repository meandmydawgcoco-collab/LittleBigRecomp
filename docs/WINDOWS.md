# LittleBigPlanet on Windows: notes

**Bring your own game.** Nothing from the game is in this repository and nothing made from it may
be added: no disc files, `EBOOT`, keys, lifted C++, saves or levels, and no finished `.exe` either,
because a finished one contains the game's code. Building is in the [README](../README.md#building-on-windows).

## What works

Checked on one PC, a Ryzen AI Z2 Extreme handheld with 1920x1080 at 120 Hz, with the European
disc BCES00141:

| | |
|---|---|
| Boot, notices, opening films, the Pod, the story map | works |
| First Steps | played from start to scoreboard; prizes and the next level's unlocking were saved and loaded again |
| Get a Grip, The Meerkat Kingdom | load and play, not finished |
| Speed | a steady 30 frames a second at 1080p, with room to spare in most scenes (about 41 without the limit); the odd frame takes 50 ms |
| Sound | music, effects, narrator and films, no clicks in four 72-second recordings |
| Settings changed while playing | full screen and window, V-Sync, 540p to 4K, filter, picture shape |
| Community levels | about 61,000 early ones can be looked through, downloaded and played: [LEVELS.md](LEVELS.md) |
| Save backups | made, and brought back at the next start |

## What isn't known, or doesn't work

- **Untested:** most later levels, create mode, a second player, and the picture on a TV or other screen.
  The controller was tested through scripted input more than by hand.
- **Online play** doesn't work. Nor do most community levels from 2009 on, or the level backups people share
  (`FAR4` archives): they come from later versions of the game than the disc's.
- **A rare stop at startup.** Three test runs stopped or froze early on. Over 37 starts in a row
  since then had none, and the cause isn't known. Starting again is enough.
- The "nothing hurts you" cheat hasn't been tried against every hazard, and hiding the score may
  not hide all of it.

## Playing

- **View + Menu** together on a controller, or **F1** or **Esc**, opens the settings. F11 is full screen.
- Everything starts as the original game. Cheats (flying, infinite lives, nothing hurts you, every
  level, jump, speed) are off until switched on, and "Reset every setting" undoes it all.
- To drop down through a ledge to the layer or platform below, push the **left stick down and jump**.

### Why 30 is the right frame rate

This game has no speed per second. Characters, physics and scripts move by a fixed amount each
frame, whatever length the frame is said to have. Sackboy's run, measured by position against the
PC's clock, is 29 units a frame at any rate:

| frames a second | run, units a second |
|---|---|
| 30.0 | 944 |
| 45.6 | 1325 |

So 60 is double speed, not smoother. The limits above 30 are in the menu, marked as fast motion.
True 60 would mean drawing in-between frames, which nobody has written for this port.
An earlier attempt here sent the game shorter steps and looked right by the game's own clock
while playing too fast; check speed against a clock outside the game.

## What was learned

**Clicks in the narrator's voice.** They came only from audio port 2, the film player (Bink), never
from FMOD's port. Films show one picture a frame while their sound plays in real time. At more
than 29.97 frames a second the sound piles up until Bink's 91,408-byte buffer is full, and then 128
samples are cut out: about 110 clicks in 20 seconds at 60, and still some at exactly 30.
`src/port/frame_step.c` gives films the console's rate at every limit and stretches a frame by a
tenth when the buffer is nearly full. Wrong turns: FMOD's updates, the audio events coming in
pairs, the SPU mixer overlapping the decoder, and thread wake-ups all looked guilty and weren't.
Recording each port by itself settled it.

**Audio blocks.** The Windows mixer keeps a steady 5.33 ms beat with a high-resolution timer. Following
the device gave two blocks every 10 ms, and the game's audio events came in pairs.

**PPU code.** `tools/ppu_fast.py` gives guest memory types of its own, so the compiler can keep
registers in registers. Function tracing is off in a build for playing (`LBP_FN_TRACE`).

**SPU code.** `tools/spu_locals.py` turns registers into locals where a lifted function allows it.
The SPU rounds floats toward zero, so on x86 the threads run with the processor set that way. FMOD's
plugins are copied into local store wherever there is room; they are position independent, so
one lift serves every place (`--reloc`) and the interpreter isn't needed for them.

**Flicker at the start.** The first notice flashed for half a second. The game shows each of those pictures
twice, and the second time it was already drawing the next one into the same memory. A picture that
was shown is now not shown again (`rsx_draw_engine_present`).

**A window that isn't 16:9** had black blocks over part of the picture. The bars were made by clearing the
whole image, and the picture was drawn without waiting for that, so the clear could win. Full screen hid it,
having no bars. One barrier fixed it.

**Blurred at 150% scaling.** Windows drew the game at 1280x720 and stretched it. The program now says it
knows the display's scale and gets all 1920x1080 pixels.

**Frame limiter.** It keeps time in 32-bit floats, which stutter once the PC has been on for days.
`PS3_CLOCK_BOOT_S` starts the guest's clock as on a console just switched on.

## A faster build

About a quarter faster, from counts of a real run. The counts come from your own game and stay on your PC.

1. Run `python tools\spu_locals.py src\spu_gen` once after `relift.py`.
2. Configure and build a second folder with `-DLBP_PGO=gen`, in the prompt `tools\win-env.bat` sets up.
3. Play a level with `LLVM_PROFILE_FILE=lbp.profraw`. `LBP_PGO_FROM` and `LBP_PGO_TO` pick the seconds counted.
4. `llvm-profdata merge -o lbp.profdata lbp.profraw`
5. Configure and build with `-DLBP_PGO=use -DLBP_PGO_DATA=<full path>\lbp.profdata`.

The build needs a processor with AVX2 (most since 2015). `-DLBP_X86_V3=OFF` builds without it.

## Where things are

| | |
|---|---|
| `src/port/menu.c`, `settings.c` | the menu and what it remembers (`settings.ini`, not in git) |
| `src/port/frame_step.c` | frame length, limiter, film pace |
| `src/port/cheats.cpp` | cheats and the volume sliders |
| `src/port/community.c` | community levels: list, download, the world they are played in |
| `src/port/controls.c`, `saves.c` | buttons and dead zones; save backups |
| `src/port/defaults.c` | what the runtime needs set for this game |
| `src/launcher` | `Play LittleBigPlanet.exe`: starts the game and says what is missing |
| `tools/relift.py` | lifts your copy and puts the hooks in |

For tests: `LBP_<SETTING>` overrides a setting (`LBP_FPS_LIMIT=30`), `LBP_FRAME_LOG=1` prints frame
times, `LBP_CHEAT_LOG=1` with `LBP_MOVE_LOG=1` prints the player's position, and `AUDIO_WAV=<file>` records the sound.

## Credits

- [benjidotsh](https://github.com/benjidotsh/LittleBigRecomp): the LittleBigPlanet port this is built on
- [sp00nznet/ps3recomp](https://github.com/sp00nznet/ps3recomp) (MIT): the recompiler and runtime
- lbp-port (MIT): some ideas for the menu

LittleBigPlanet belongs to Sony Interactive Entertainment and Media Molecule. This is a fan project,
not connected with either.
