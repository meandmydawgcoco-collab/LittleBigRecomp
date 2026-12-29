# Community levels

The menu's **Levels** page (F1, or View + Menu) lists levels players made, downloads the one you
choose and starts the game again with it **in place of First Steps**. Go to Story, The Gardens,
First Steps to play it. *Game > Back to the story* starts the original again.

Controller: **A** downloads, and A again plays. **X** picks one at random, **Y** spells a search with the
stick. With a keyboard, just type.

Your own save isn't touched: a level is played with a copy of it, in `levels/world`, made anew each time.
Prizes and scores from community levels therefore don't come back with you.

## The list

**One click:** double-click **`Get Community Levels.exe`**, beside `Play LittleBigPlanet.exe`. It takes
half an hour to 2 hours, once, and if it's stopped it goes on where it stopped the next time. The builder offers to run
it at the end of the build, too. Then press F1 (View + Menu) in the game and go to Levels.

No levels and no list are in this repository. The list is made on your own PC from the copy of the
LittleBigPlanet level server that archive.org keeps. This is what the one click runs:

```bat
mkdir levels
python tools\levels_fetch.py levels.db
python tools\levels_list.py levels.db levels\list.tsv 800
```

The first reads through a 2.65 GB database over the net, keeps what it needs (about 300 MB) and goes on
where it stopped if you run it again. The second writes the list the menu reads (about 8 MB, 61,000
levels); `levels.db` can go after that.

**The zips (about 5 GB each) are never downloaded.** archive.org hands out single files from inside a zip, and
a level is a handful of files named by their SHA-1. `src/port/community.c` asks for the level's own file,
reads from it which others it uses, asks for those, and checks each against its name.

## Which levels

The disc's version reads levels saved in formats up to `0x23D`. In samples of 8 from every three days:

| published | readable |
|---|---|
| before 18 December 2008 | all of them |
| 18 December 2008 to January 2009 | about one in five |
| later | hardly any |

The menu refuses a newer one and says so. `levels_list.py` takes everything from the first period, and
looks at the first 12 bytes of the most loved later ones.

## What has been tried

Two levels were downloaded and played at a steady 30 frames a second: "runners part 1", chosen through
the menu, and "The Escape From Grumble Volcano". Thousands haven't been tried. Levels that send you on to
another level (sub-levels) can't do that here.

The restart is done by `Play LittleBigPlanet.exe`. Started with `tools\run.py`, the game only closes; start it
again yourself and the level is there.

## How it works

`blurayguids.map` gives every file of the story a number and a SHA-1, and `data.farc` holds the files by
SHA-1. The world a level is played in has its own copy of both: the level's files are added to
`data.farc`, and number 26374 (First Steps) points at the level. Sounds are hard links, and the rest of
the disc is a junction to yours.
