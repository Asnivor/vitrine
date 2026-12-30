# MSX core

The MSX1 (core id `msx`): Europe's, America's and Japan's, or C-BIOS. The design, the research and the status are in
[`docs/msx.md`](../../../docs/msx.md).

- `msx.cpp`: the machine:
  - the Z80 (its M1 wait states);
  - the slots (primary and expanded) and the PPI;
  - the TMS9918A/9929A and the PSG with its joystick and cassette ports;
  - the keyboard, the key click, the tape (flash loading and loader acceleration), the printer port, the services.
- `cartridge.*`: the game cartridges' mappers (Konami, Konami with SCC, ASCII 8K/16K with and without SRAM, R-Type,
  Cross Blaim, Harry Fox), the guess, and the battery RAM.
- `known_roms.inc`: the few ROMs whose mapper the guess gets wrong, by SHA-1. `sram_roms.inc`: those whose board has
  battery RAM.
- `disk.*`: the Philips/Sony disk interface (a WD2793 at &7FF8 in its disk ROM's slot) and the .dsk images.
- `keyboard.*`: the keyboard matrix and the on-screen keyboard's layouts (international, Japanese).
- `tests/msx_tests.cpp`:
  - C-BIOS and the models boot;
  - BASIC runs what is typed;
  - determinism and states;
  - mappers and the SCC;
  - tapes in each mode;
  - the hidden surveys.

It brought these shared pieces:
- the SCC device, `src/devices/sound/scc`;
- the MSX CAS tape format, `src/devices/storage/tape/formats/msx_cas`;
- the TZX reader's block &4B (TSX).

Vitrine's own code, written from the MSX standard's documentation and the community's. BizHawk's MSXHawk (MIT) was
read, not ported. C-BIOS (BSD-2-Clause) ships as firmware: see `firmware/msx/README.md`.
