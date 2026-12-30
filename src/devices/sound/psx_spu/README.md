<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PlayStation sound processor

The board calls `advance` in CPU clocks and `sample` once every 768 clocks.
The latter takes a stereo CD input and returns the native 44.1 kHz output.
Register offsets are relative to 1F801C00h. Sound RAM indices count 16-bit
words. DMA moves pairs of halfwords through the same FIFO as manual writes.

The integer mixer follows the sound processor chapter of psx-spx. The
interpolation coefficients are the hardware ROM values grouped by phase.
The transfer slots are evenly spaced and the decoder reads a whole block
at once. These approximations affect IRQ timing. Sweep corner cases, key
delays and reverb rounding still need hardware comparisons.

Run [psxspu] for component tests, [psxprogram] for local DMA and register
tests, and [psxbios] for the BIOS output length and level checks.
