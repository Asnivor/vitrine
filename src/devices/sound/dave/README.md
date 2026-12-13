<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Dave, the Enterprise's memory, interrupt, keyboard and sound chip

The Enterprise 64/128's custom companion to Nick: the page registers for the four 16 KB Z80 segments of
the 4 MB space (ports B0-B3), the wait states a video-page access takes, the interrupt controller (B4),
the keyboard matrix (B5), the joystick/tape inputs (B6), the tape output (B7), the sound clock select
(BF), and the sound: three tone channels, noise, a 1-bit D/A and per-channel left/right volumes
(A0-AF), through the machine's `StereoSynth`.

## Where it comes from

The interrupt controller, the paging and the ports are ported from MAME's `dave.cpp` and `ep64.cpp` (Curt Coder,
BSD-3-Clause; `licenses/MAME-enterprise-BSD-3-Clause.txt`). The main session rewrote the worker's version
(2026-12-13): it read the keyboard row from B5's high nibble (the row is the low four bits), invented an interrupt
register layout and raised /INT whatever the enables said, so EXOS never reached its keyboard loop.

The sound is Vitrine's own (MAME's has no noise, filters or ring modulation either): the three tone counters and the
noise at Dave's 250 kHz (8 MHz / 32), every change of the panned output handed to `StereoSynth` as a band-limited
step.

## The model

- **Interrupts (B4)**: four sources, each a level and a latch that sets on the level's rising edge: the selectable
  source (A7 bits 5-6: 1 kHz, 50 Hz, or the edges of tone 0 or 1), 1 Hz, INT1 (Nick's VINT) and INT2 (the expansion
  bus). Writing B4 sets the enables (bits 0, 2, 4, 6) and clears the latches written with a 1 (bits 1, 3, 5, 7);
  /INT is any enabled latch.
- **Keyboard (B5)**: the row is the low four bits written; reading gives that row's keys, active low. Bits 4-7 are the
  printer strobe, the tape monitor and the two tape remotes (the core takes REMOTE 1 as the motor).
- **Sound**: tone periods of 12 bits (250 kHz / (n + 1) half-periods); A7 bits 0-2 hold a tone in sync (low,
  stopped); bits 3 and 4 turn the left or right output into a D/A of A8's or AC's value; the noise is a 17-bit
  polynomial counter clocked at 31.25 kHz or by a tone (A6 bits 0-1).
- **Not yet heard**: the tones' polynomial distortion, high-pass filter and ring-modulation bits, the noise's
  shorter polynomials, low-pass and ring modulation.

## Tests

`tests/dave_tests.cpp` (`[dave]`): paging and read-back; the keyboard row; the interrupt latches, enables and
acknowledges for 50 Hz, 1 Hz and INT1; the 1 kHz and tone-clocked selectable interrupt; a tone in the synth.
