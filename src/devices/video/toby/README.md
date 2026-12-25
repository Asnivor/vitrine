<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Macintosh II Video Card ("Toby")

Apple's first NuBus display card (630-0153, 1987), as sold with the Macintosh II: 640 x 480 in 2, 4, 16 or 256
colours, from 512 KB of video memory (the fully fitted card), a TFB controller and a Bt453 palette.

- The card decodes 20 bits, so it repeats each megabyte of its slot and works in the 24-bit address map.
- Its data lines are inverted; the picture starts 32 bytes into the memory; a row is 128 bytes at one bit a pixel and
  doubles with the depth.
- It interrupts at the start of the vertical blanking, until the program writes to `$A0000`.

The raster is the 13-inch AppleColor monitor's: 30.24 MHz, 864 pixels by 525 lines, 66.7 Hz.

**Ported from** MAME's `src/devices/bus/nubus/nubus_m2video.cpp` (BSD-3-Clause, R. Belmont).

**Not modelled:** the TFB's timing registers (the picture is always 640 x 480, which the card's own driver sets) and
its base address registers.

**Tests:** `tests/toby_tests.cpp`.
