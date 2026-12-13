<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MOS 8563 / 8568 VDC

The VDC provides a register selector/status port and a data port. It owns its video RAM, with auto-incrementing CPU access through register 31 and pending block copies and fills through register 30. The host supplies elapsed 16 MHz ticks. The ready bit reflects pending memory work and vertical blank follows the programmed raster counters.

The renderer supports RGBI text and bitmap data, character sets in RAM, per-cell foreground, underline, blink, reverse video and the cursor. The C128 samples its output at the VIC frame boundary. The component implements an original register-level model with approximate transfer timing and frame-sampled rendering.

See [C128](../../../../docs/c128.md) for status and references. Component tests live in `tests/vdc8563_tests.cpp`.
