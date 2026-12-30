<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# YMF292, "SCSP"

Yamaha's sound chip of the Saturn: 32 slots that play samples of 8 or 16 bits or modulate each other, each with an envelope and a slow oscillator, a
signal processor of 128 steps (`ScspDsp`), three timers, a MIDI port, DMA, and the interrupts of the 68000 beside it. The chip owns the 512K
of sound memory. `step()` does one of the 32 slots, so that the 68000 sees the registers change within a sample.

Ported from Ymir @ d82da4045e `hw/scsp` (GPL-3.0-only). `[scsp]` tests it. The MIDI port has nothing at its other end.
