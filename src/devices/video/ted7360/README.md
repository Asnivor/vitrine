<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# TED (MOS 7360/8360)

The Text Editing Device: the C16's, C116's and Plus/4's one chip for video, sound, the three timers, the keyboard
latch and the clock (the CPU's double and single clock, the DMA that halts it, the DRAM refresh).

**Ported from:** plus4emu by Istvan Varga (github.com/istvan-v/plus4emu), `src/ted.hpp`, `ted_main.cpp`,
`ted_read.cpp`, `ted_write.cpp`, `ted_snd.cpp`, `ted_init.cpp` and `render.cpp`; the colours (`ted7360_palette.*`)
from `ted_api.cpp` (`convertPixelToYUV`) and `display.cpp`. GPL-2.0-or-later; Vitrine takes them under GPL-3.0-or-later.
plus4emu's TED is cycle-exact and was measured against real chips; MAME's `mos7360` (BSD-3-Clause) is now modelled the
same way, and VICE's `xplus4` (line-based) was the cross-check for the register map.

## The model

- **`clock()` is one single-clock cycle** (PAL 886.7 kHz, 57 to a line, 312 lines; NTSC 894.9 kHz, 262 lines),
  in two halves. The horizontal counter (`$FF1E` / 2) runs 0-113 through them.
  - **Even half:** the column's events (the display window, the DMA's start at 102, the refresh at 74-84, the
    horizontal sync at 90-98, the line counter at 96), then the CPU's cycle (or, while the DMA holds it, a cycle
    with RDY low, then the DMA's own fetch), timer 1.
  - **Odd half:** the CPU's cycle in double clock; in single clock (the display's fetch window, the refresh,
    `$FF13` bit 1) the TED's bitmap/character fetch, or an idle or refresh read. Timers 2 and 3.
  - Each half draws 4 pixels: 456 to a line.
- **Delayed events:** what the chip does a cycle or a character after it is set (a mode change, a colour register's
  first pixel, a scroll, the DMA's five-cycle start) is a bit in one of two masks, processed at the next even or
  odd half: plus4emu's scheme, kept as it is.
- **The bus:** a template parameter (no virtual calls). The machine runs the CPU when the TED says, answers the TED's
  fetches (`TedFetch`: the DMA sees memory as the CPU does; the bitmap fetch RAM or ROM by `$FF12` bit 2) and takes
  the IRQ line and the sound. The CPU's data bus (`data_bus`) is what a DMA cycle the CPU still had reads.
- **Sound:** two square-wave voices, voice 2 also noise (an 8-bit polynomial counter), the DAC mode (`$FF11` bit
  7), clocked at single clock / 4 (221 kHz); the output stage's measured distortion table on two samples' sum.
- **The picture:** a television's beam: a line from the horizontal sync, a frame from the line after the vertical
  sync begins, each half-cycle's flags (sync, blanking, burst) kept for a monitor model.

## Tests

`tests/ted7360_tests.cpp`: the frame's length (PAL and NTSC), the CPU's cycles in double and single clock and on
bad lines, timer 1's count and interrupt, the raster interrupt's line, a voice's period, the keyboard latch.
