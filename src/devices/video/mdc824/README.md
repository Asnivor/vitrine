<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Macintosh Display Card 8*24

Apple's second generation of NuBus display cards (1990): the 8*24 (1 MB, ROM MDC 1.2) and the 4*8 (512 KB, ROM MDC
1.0.1), which differ in their memory and ROM only. A JMFB controller, a clock synthesiser and a palette with 24-bit
colour.

- The card reads three sense lines to tell the monitor on its cable: here the 12-inch RGB (512 x 384), the 13-inch RGB
  (640 x 480), the Portrait Display (640 x 870), the 16-inch (832 x 624) and the 21-inch (1152 x 870).
- 1, 2, 4 or 8 bits a pixel at any size the memory holds, and 24 bits packed in three bytes, which the processor sees
  as longwords.
- It interrupts at the start of the vertical blanking.
- Its registers are beyond the first megabyte of the slot, so its driver reaches them in 32-bit mode.

**Ported from** MAME's `src/devices/bus/nubus/nubus_48gc.cpp` (BSD-3-Clause, R. Belmont and Vas Crabb).

**Not modelled:** the raster is the monitor's own, whatever the timing registers and the clock synthesiser are given
(the card's ROM gives them the same); interlaced (television) modes and their convolution.

**Tests:** `tests/mdc824_tests.cpp`.
