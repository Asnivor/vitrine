# The game shelf

Backlog 41. The start screen's second list: **Games**, beside **Machines**. The user adds the folders their games are in;
Vitrine lists the games, tells each one's machine, and starts it there with the game in its drive or deck.
Nothing is copied, moved or changed: the shelf only keeps the list.

## Finding games

`host::GameShelf::scan` (`src/host/shelf/`) goes through the folders and those inside them, on a thread of its own.
A zip counts as one game, told by the first file in it that is one. The sides and disks of a set become one game when they
share a folder and, by TOSEC's way of naming, everything but the "(Side A)" or "(Disk 1 of 2)".

A game's machine is told by, in this order (`host/shelf/recognise.cpp`):

1. **What is in the file**: the signatures of tapes, cartridges, snapshots and disks; the sector numbers of a DSK (a CPC's
   own formats number from &C1 or &41); an IPF's platforms.
2. **Its extension**, where only one machine has it (`.tzx`, `.st`, `.atr`).
3. **Its folder's name**, the nearest that names a machine ("Commodore C64", "Sinclair ZX Spectrum"), by TOSEC's names
   and MAME's short ones. It chooses among the machines that share an extension or a format, and never overrules a format
   that only one machine has. A folder with a year in brackets is a game's own, and names no machine ("Dragon Buster
   (1987)(Dempa)"); nor does a format's ("[M5]").

Every machine Vitrine has is in the tables. A `.rom`, `.img`, `.d88`, `.cue` or `.chd` with nothing in it that tells its
machine is left out, unless its folder names one.

Where these leave more than one, the first is marked as a guess ("?"), and the panel on the right offers the others.

The model comes from the name's tags: "(128K)" starts a 128, "(AGA)" an Amiga 1200, a Spectrum `.dsk` a +3, `.trd` and `.scl` a
Pentagon, `.lha` the WHDLoad set-up, `.cpr` a GX4000. Without one, the Spectrum is a 48K, and others are as last used.

## A machine fitted for its game

Where that machine has nowhere to put the file, or refuses it, `host::fit_game` looks for one that takes it: first the
same machine with one setting changed (a disk interface fitted, a memory expansion), then the core's other presets. So a
TI-99/4A gets its disk controller, a Laser 200 its 16 KB, a Microbee disk a Microbee with a drive. Each is tried by making
the machine and inserting the file, which happens only when the first refuses. A message says what was fitted.
A machine that the user has settled for the game, or given with `--sync`, is never changed.

## What is kept for a game

Picking a machine or a model for a game on the start screen, or changing the machine's settings while it plays, is kept for
that game, and leaves the machine's own settings as they were. The list and these choices are in `shelf/games.json` beside
the states and movies; the folders are in `config.json` (`shelf/folders`).

## Without the GUI

- `vitrine-cli shelf <folder>...` lists the games with their machines and set-ups; a "?" marks a guess.
- `vitrine-cli run --game <file>` runs a game's file on the machine it is for. Give `--game` again for its other disks or
  sides, `--core` to choose the machine, `--sync` to change the set-up.
- `vitrine --shelf <folder>` opens the start screen with that folder's games (for screenshots).

## Not done

- Loading by itself: a tape or disk goes in, and the machine is started, but the loading command is still typed by hand on
  machines that need one.
- Artwork in the list, and recent games first.
- Formats found in collections that their machines don't read yet: the Adam's `.img`, the Nascom's `.tap` and `.dsk`, the
  EXL 100's disks, the Colour Genie's `.cmd`, the FM-7's `.imd`, the X1's `.xdf`, the MZ-2500's `.hdm`, the Microtan's `.rom`.

## Checked (2026-12-23)

Against the test collections, which hold about 50,000 games of 60 machines: each machine's folder gives its own machine
for all but a few dozen files, which lie in the wrong folder or none. Up to three files of each type were then started on
each machine, 628 in all: 68 needed something fitted, and got it.
