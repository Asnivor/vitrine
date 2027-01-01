# ULAplus (ZX Spectrum)

ULAplus is a replacement ULA with a 64-colour palette that software can set. It exists as the
ULAplus chip, the SLAM+ and ZX-HD boards, and on the ZX-Uno and the Spectrum Next. The user asked
for it on 2026-10-14. In Vitrine it's a **sync setting**, **ULAplus** (`ulaplus`), on by default on
every Spectrum model; the palette stays off until software turns it on. It changes what the
machine reads from its ports and what it draws, so movies and states record it.

## Sources

- **The specification:** the Sinclair FAQ Wiki's ULAplus page
  (https://sinclair.wiki.zxnet.co.uk/wiki/ULAplus), version 1.1.
- **The details it leaves open** (decoding, read-back, reset): the ZX-Uno's FPGA ULA,
  `cores/Spectrum/common/ula_radas.v` in https://github.com/zxdos/zxuno. It was read for its
  behaviour; nothing was copied.

## How it works

- **Ports, fully decoded:** `&BF3B` is the register and `&FF3B` the data. Both are odd addresses
  with A1 high, so they clash with nothing else on the 48K, 128 or +3.
- **The register:**
  - bits 7-6 are the group: 00 the palette, 01 the mode (10 and 11 are reserved);
  - bits 5-0 are a palette entry.
- **The data:**
  - in the palette group, the selected entry, a GGGRRRBB colour;
  - in the mode group: bit 0 turns the 64-colour palette on, bit 1 is grayscale (each entry is then
    an intensity).
- **Reading:** `&BF3B` gives the register, `&FF3B` the entry or the mode.
- **Drawing,** with the palette on:
  - an attribute's FLASH and BRIGHT pick one of four 16-entry tables (FLASH×2 + BRIGHT);
  - INK is entries 0-7 of the table, PAPER entries 8-15;
  - nothing flashes;
  - the border is the first table's paper (entry 8 + border).
- **Colours:** blue's missing third bit is the OR of its two. Each 3-bit level fills 8 bits by
  repetition (`hml` becomes `hmlhmlhm`). The palette is kept as ready-to-draw colours, refreshed
  when it's written, so drawing costs nothing extra.
- **Reset:** /RESET (the reset button) turns the mode off and keeps the palette, as the ZX-Uno does.
  Power-on clears the palette too.
- **State:** the palette, the register and the mode are in the ULA's state (its section's
  version 2).
- **Snapshots:** SZX's `PLTT` block (the flags, the register and the 64 entries) is read when a
  snapshot loads and written by `write_szx`. A `.z80` can't hold the palette.
- **RZX:**
  - a recording replays ULAplus reads like any other port read;
  - with ULAplus fitted, Vitrine's recordings start from an SZX with `PLTT`, so a recording begun
    mid-game replays in its colours (`rzx_tests`/`ulaplus_tests`).

## Test software

Freeware with ULAplus support, in the gitignored `tests/data/local/ulaplus/` (from Spectrum
Computing):
- All Hallows (Rucksack Games, 2018): a ULAplus version and a standard one;
- Battery's Not Precluded (Jonathan Cauldwell, 2009);
- Uwol, Quest for Money (2009).

All Hallows' ULAplus version, on a 128 with ULAplus on, draws its castle and walls in the game's own
navy and slate where the standard ULA shows red and magenta; it plays exactly the same. Other
sources:
- **The ULAplus 10th Anniversary Collection** (itch.io, sourcesolutions): over 300 distributable
  games and 20 demos as `.tap`.
- **Arcade Game Designer:** from version 2.3, games made with it can use ULAplus.

## Open

- **The Timex 512-pixel mode** (the mode group's hi-res bits): its ink and paper stay the Timex's own. The second screen
  and the 8 by 1 hi-colour mode do use the palette.
- ~~**The `.scr` files with a palette**~~ **Done 2026-12-11:** the Snapshot slot takes `.scr`: 6912 bytes (a
  screen) or 6976 (a screen and its 64 palette entries). The screen goes into the screen being shown (bank 7
  while the 128's shadow screen is), as Fuse opens one; with ULAplus fitted the palette is loaded and palette
  mode turned on, without it the palette is ignored and the machine says so. Tests in `ulaplus_tests.cpp`.
