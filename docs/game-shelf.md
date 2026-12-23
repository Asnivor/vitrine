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
3. **Its folder's name**, the nearest that names a machine ("Commodore C64", "Sinclair ZX Spectrum"). It chooses among the
   machines that share an extension. It never overrules what is in the file.

Where these leave more than one, the first is marked as a guess ("?"), and the panel on the right offers the others.

The model comes from the name's tags: "(128K)" starts a 128, "(AGA)" an Amiga 1200, a Spectrum `.dsk` a +3, `.trd` and
`.scl` a Pentagon, `.lha` the WHDLoad set-up, `.cpr` a GX4000. A PC's disk of 720 KB or 1.44 MB starts a 486 and one of
1.2 MB a 286, which have the drives for them. Without one, the Spectrum is a 48K, and others are as last used.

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
- The recognition covers the popular machines. The rest are found through their folder's name once added to the tables in
  `recognise.cpp`.
