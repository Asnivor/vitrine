<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# YMF292, "SCSP"

Yamaha's sound chip of the Saturn: 32 slots that play samples of 8 or 16 bits or modulate each other, each with an envelope and a slow oscillator, a
signal processor of 128 steps (`ScspDsp`), three timers, a MIDI port, DMA, and the interrupts of the 68000 beside it. The chip owns the 512K
of sound memory. `step()` does one of the 32 slots, so that the 68000 sees the registers change within a sample.

The DSP's program usually stays the same for as long as a game runs. Once it has for 64 samples, `ScspDspCode` translates it into instructions of the
host, in pieces of four steps, one for each slot. A piece in which something is written to the sound memory stays with the
interpreter, as the slot reads there between the steps. A test runs random programs both ways and compares everything.

Ported from Ymir @ d82da4045e `hw/scsp` (GPL-3.0-only). `[scsp]` tests it. The MIDI port has nothing at its other end.
