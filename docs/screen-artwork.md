<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Screen artwork

Some machines' pictures were only complete with something printed: the scene behind the segments of an LCD game, or the coloured sheet
that lay on a Vectrex. That artwork is its makers', so Vitrine has none of it, and shows the user's copy, as with firmware.

## What can have it

A core says so in `CoreFactory::artwork()`: for each game its name in MAME, its title, its model and other names it goes by. The website,
the firmware page and the command line all work from that list. So far:

| Core | Artwork | Setting |
|---|---|---|
| `gamewatch`, `lcdgames` | the background behind the segments | Printed background |
| `vectrex` | the overlay, chosen by the title in the cartridge's ROM | Overlay, and how much of it is seen in the dark |

Not yet: the overlays of Entex's Select-A-Game (#705), and games with a fluorescent or LED display whose fronts were printed. The Odyssey's
sheets are drawn by Vitrine ([odyssey.md](odyssey.md)).

It only changes the picture, never the emulation: movies and states are the same with it and without.

## Which file is whose

The files lie in `userdata/screen-artwork`, in folders or not (`--screen-artwork-dir` for the command line). A file is a zip archive with a
MAME layout in it, or one PNG picture, which is stretched to the screen. **Its contents are never compared with a list**: anybody's
picture of a background does. In this order (`src/host/screen_artwork`):

1. what the user chose for the game on the firmware page;
2. MAME's name: `gnw_ball.zip`;
3. the game's own name or number, without regard to capitals, spaces, punctuation, brackets or the series in front:
   `Ball.zip`, `Game & Watch - Ball (Nintendo).zip`, `AC-01.png`;
4. the layout in an archive with any other name, if a comment in it names the game;
5. MAME's one file for many games: `vectrex.zip`.

Where a name fits several games (`Fire.zip`: Nintendo made two), none of them gets it: the firmware page names them, and the
user chooses. A Vectrex cartridge that isn't in the list gets the picture called as its own file is.

`vitrine-cli screen-artwork [--core <id>]` lists the games, the file each has and why.

## Our own copy for tests

`tests/data/local/artwork/mame` (never committed) has MAME's files. `scripts/pack-artwork.ps1` puts the layouts and backgrounds of
them, without the photographs of the cases, into `dist/vitrine-artwork.zip`; `package.ps1 -Output` runs it and unpacks the zip
into `build/output/userdata/screen-artwork`. The pictures must not be committed, published, or seen in a screenshot on the website.

## How it is drawn

- **LCD games:** the background takes the place of the plain paper. A dark segment multiplies it, as the liquid takes light away.
  Most prints are smaller than the glass. The case covers the rest: the core says which part is seen (`VideoView::used`), and the case is
  drawn round that. Where a segment lies a little outside the print, the part is so much larger, and the print goes on there as in a mirror.
- **Vectrex:** each colour of the sheet lets its own part of the tube's light through. A little of the sheet is seen in the dark too, by the
  light of the room (a setting, by eye). Its solid ink hides the tube.
