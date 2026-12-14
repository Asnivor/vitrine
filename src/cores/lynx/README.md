# Camputers Lynx core

The Camputers Lynx (core id `lynx`): the 48K, 96K and 128K. The design, the research, the status and the open
items are in [`docs/lynx.md`](../../../docs/lynx.md); the working log is
[`docs/lynx-progress.md`](../../../docs/lynx-progress.md).

- `lynx.cpp`: the machine:
  - the Z80A at 4 MHz (6 MHz on the 128K);
  - the banked memory: eight 8K pages, several banks written at once, reads from the lowest selected;
  - the MC6845 (type 2) at the machine's own clock, walking the three colour planes (red, green, blue and the
    alternative green bank) into the raster with the border;
  - the keyboard (ten lines), the 6-bit DAC, the cassette (with the ROM's loader accelerated), the VSYNC
    interrupt, the services.
- `keyboard.*`: the matrix and the on-screen keyboard's rows, with the machine's legends.
- `tap.*`: the `.tap` signal (MAME's `camplynx_cas.cpp`), one block per file.
- `disk.*`: the FD1793 on ports &50-&57, its control latch and the `.ldf` image (MAME's `camplynx_dsk.cpp`).
- `tests/lynx_tests.cpp`: the models, the prompt, the determinism and states, the banking, the tapes (both
  loaders, accelerated and real time), the disks (directory, `EXT MLOAD`, CP/M) and the audio length.
