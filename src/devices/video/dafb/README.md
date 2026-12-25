<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# DAFB

`Dafb`: Apple's "Direct Access Frame Buffer", the picture of the Macintosh Quadra 700 and 900: 2 MB of video memory, the
registers of its base and stride, the "Swatch" timing generator with its interrupts, an AC842A palette, and the gate
("Turbo SCSI") that holds the processor until the SCSI chip has a word or wants one.

- **Depths:** 1, 2, 4 and 8 bits a pixel through the palette, and 32 bits straight.
- **Monitors:** Apple's 13-inch RGB (640 x 480), 15-inch portrait (640 x 870, monochrome), 16-inch (832 x 624) and
  21-inch (1152 x 870). The ROM knows each by three pins of its plug. For the two large ones the ROM and the system use
  Apple's "Page-White Gamma", which makes white a little yellow; that was meant for those tubes' own bluer white.
- **Ported from** MAME's `src/mame/apple/dafb.cpp` (BSD-3-Clause, R. Belmont): the registers.
- **Not modelled:** the raster made from the timing registers (the monitor's own is used), the convolution for
  interlaced monitors, the 16 bits a pixel that the Quadra 950's later chip has, block writes.
- **Tests:** `tests/dafb_tests.cpp` (`[dafb]`).
