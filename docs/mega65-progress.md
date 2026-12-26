<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MEGA65: the worker's progress

For an agent that takes this up afresh. Branch `cl/mega65`, edit tree `G:\Repos\vitrine-wt\w-mega65`. The main session
builds; this tree never does. The design and its sources are in [mega65.md](mega65.md).

## Where things are (2026-12-26)

Stage 1, written and committed, **never compiled**: `devices/cpu/m45gs02`, `devices/video/vic4`, `cores/mega65`,
`tests/roms/mega65`, the registrations. The first build is asked for with
`targets=vitrine_tests,vitrine_cli filter="[m45gs02],[vic4],[mega65],[testrom],[allcores]"`.

Local files, in `G:\Repos\vitrine\tests\data\local\mega65\`:
- `book/`: the MEGA65 Book's TeX (GFDL). `core-src/iomap.txt`: every register. `xemu-src/`: Xemu's MEGA65 files.
- `openroms/`: the Open ROMs' builds and licence; `firmware/mega65/mega65-openroms.rom` is the one used.
- `programs/`: 22 free programs from files.mega65.org (D81, PRG); `system/`: BASIC65.D81, the SD card's programs.
- `filehost/catalogue.json`: what the file host lists without a login (423 files, with their paths).

## Done since

Builds 1 and 2 passed all but the test ROM's digests. The Open ROMs ship (`firmware/mega65`). Sprites, bitplanes and the
audio DMA are in. The test ROM's digests are from build 2; **after build 3 run `test-rom --update` again** (the lag
count changed: reads of $D610 and $D613 now count as input) and look at the pictures first.

## Next

1. Mend what the first build finds. Look at the pictures of the test ROM and of the Open ROMs' start.
2. The test ROM's digests, once its picture is right.
3. The MEGA65's ROM, when the main session has fetched it: its SHA-1 as `mega65.rom.<version>`, the `rom` setting,
   the built-in drive as unit 8, BASIC 65 to READY, then the programs in `programs/`.
4. The VIC-IV's sprites and bitplanes (Xemu's `vic4.c`, from `vic4_draw_sprite_row_16color` on), then what the
   programs need.
5. The launcher card (a free photograph of a MEGA65), the keyboard's own style, `loading.cpp`'s scripts for D81.
6. `docs/remaining-machines.md` and the checklist lose the MEGA65 only when real programs run.
