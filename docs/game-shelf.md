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
machine is left out, unless its folder names one. A `.wav` is a game
only with an Apple I's addresses in its name, as TOSEC has its tapes ("[2000.21FFR, 2000R]").

4. **What the media tool knows** (`media/registry/formats.h`), where those tables have no answer: by the file's contents,
   or by an extension only one kind of file has. So a format added to the media tool starts its machine too. A name such
   as `.raw`, `.hdf` or `.txt` says nothing by itself: a file called that is judged by its contents, when it is opened by
   itself, and is passed over in a folder.

Where these leave more than one, the first is marked as a guess ("?"), and the panel on the right offers the others.

The model comes from the name's tags: "(128K)" starts a 128, "(AGA)" an Amiga 1200, a Spectrum `.dsk` a +3, `.trd` and
`.scl` a Pentagon, `.lha` the WHDLoad set-up, `.cpr` a GX4000. A PC's disk of 720 KB or 1.44 MB starts a 486 and one of
1.2 MB a 286, which have the drives for them. Without one, the Spectrum is a 48K, and others are as last used.

## A machine fitted for its game

Where that machine has nowhere to put the file, or refuses it, `host::fit_game` looks for one that takes it: first the
same machine with one setting changed (a disk interface fitted, a memory expansion), then the core's other presets. So a
TI-99/4A gets its disk controller, a Laser 200 its 16 KB, a Microbee disk a Microbee with a drive. Each is tried by making
the machine and inserting the file, which happens only when the first refuses. A message says what was fitted.
A machine that the user has settled for the game, or given with `--sync`, is never changed.

## A game that loads by itself

Where a machine waits for a command, Vitrine types it, on the machine's own keys and with its own tape deck's Play, as its
user would (`src/host/typing/`). `loading.cpp` holds what to type for each machine, model and kind of file, and looks into
the file where that decides it: `CLOAD` or `CLOADM` by the program on a Dragon's tape, `RUN"` and the right file's name on
a CPC disk, `SYSTEM` and the name on a TRS-80's tape. `typist.h` describes the scripts. A movie records the keys as ordinary
input, so it plays back without any of this.

Any key of the machine's pressed by the user stops the typing. Settings > Vitrine > "Start a shelf game by itself" turns it
off. From the command line, `--game` types by itself, `--type SCRIPT` types something else, and `--type ""` nothing.

## Starting what is put into a machine

- **The media screen's "Run"** restarts the machine as it is set up, with what is in that slot, and types what
  starts it, whatever the setting above says. It shows for media that came from a file.
- **Settings > Vitrine > "Media you insert":** "Insert only" (the default), or "Restart and run it". That goes for the first
  medium only: a disk changed in a game, and anything put in while a movie records or plays, never restarts the machine.
- **Files dropped on the start screen** start on the machine they are for, a game's disks together.

**Companion cartridges.** Some machines have no BASIC of their own, and their tapes or disks start only with its cartridge
in. That is put in first (`companions()` in `src/host/shelf/start_game.cpp`), if the slot is empty and the core's firmware
has it; the core declares it as optional firmware. They are the Sord M5's BASIC-I, the Sorcerer's Standard BASIC (for a
BASIC tape; a machine-code one loads from the monitor), TI Extended BASIC for a TI-99's disks, the EXL 100's ExelBASIC,
and Bally BASIC or AstroBASIC for an Astrocade's tapes of 300 or 2000 baud.

**Which media start is listed and tested.** `[starts]` (`tests/unit/host/media_starts_tests.cpp`) goes through every core,
preset, slot and extension. Each needs a script in `src/host/typing/loading.cpp`, or a line in `tests/media/starts.txt`:
the machine starts it itself, it can't be started and why, or it is still open.

## What is kept for a game

Picking a machine or a model for a game on the start screen, or changing the machine's settings while it plays, is kept for
that game, and leaves the machine's own settings as they were. The list and these choices are in `shelf/games.json` beside
the states and movies; the folders are in `config.json` (`shelf/folders`). The Games list can be ordered by name or with
recently played games first. The choice is in `launcher/shelf_order`, the games played in `launcher/played`.

The selected game's box art shows beside its title where the game would have it while it runs: on a Spectrum by the file's
MD5, on the CPC, C64, C16, VIC-20, MSX, Amiga and Atari 8-bit by its name. It is looked up when a game has been selected for
a moment, and not at all with "Box art and media scans" off. Files over 8 MB are left out.

## Without the GUI

- `vitrine-cli shelf <folder>...` lists the games with their machines and set-ups; a "?" marks a guess.
- `vitrine-cli run --game <file>` runs a game's file on the machine it is for. Give `--game` again for its other disks or
  sides, `--core` to choose the machine, `--sync` to change the set-up.
- `vitrine --shelf <folder>` opens the start screen with that folder's games (for screenshots).

## Not done

- Formats found in collections that their machines don't read yet: the Adam's `.img`, the Nascom's `.tap`, the
  EXL 100's disks, the Colour Genie's `.cmd`, the FM-7's `.imd`, the X1's `.xdf`, the MZ-2500's `.hdm`, the Microtan's `.rom`.

## Checked (2026-12-23)

Against the test collections, which hold about 50,000 games of 60 machines: each machine's folder gives its own machine
for all but a few dozen files, which lie in the wrong folder or none. Up to three files of each type were then started on
each machine, 628 in all: 68 needed something fitted, and got it.

## Games that don't start by themselves yet

- **Enterprise:** TOSEC's zips hold bare program files, which the machine reads from an EXDOS disk; Vitrine has no slot
  for them. They need a disk made of them.
- **TR-DOS disks** start on the Pentagon 128 only: the other machines with a Beta 128 have other menus.
- **CPC tapes** whose program loads its next part with a prompt ("Press PLAY then any key") wait for that key.
- *Goody* (Opera Soft, the protected tape) goes back to BASIC after its picture, on a 464 and a 6128. Not looked into.
