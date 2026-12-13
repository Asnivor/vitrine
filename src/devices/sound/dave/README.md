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

The sound is Vitrine's own: MAME's `dave.cpp` has only the plain tone/channel envelope, so the polynomial
distortion, the filters, the ring modulators and the noise's counter selection are built from the chip's own
documentation (DPC/Dave/1 Issue 5) and IstvanV's community notes. The tone counters and the mix run at Dave's
250 kHz (8 MHz / 32), every change of the panned output handed to `StereoSynth` as a band-limited step.

## The model

- **Interrupts (B4)**: four sources, each a level and a latch that sets on the level's rising edge: the selectable
  source (A7 bits 5-6: 1 kHz, 50 Hz, or the edges of tone 0 or 1), 1 Hz, INT1 (Nick's VINT) and INT2 (the expansion
  bus). Writing B4 sets the enables (bits 0, 2, 4, 6) and clears the latches written with a 1 (bits 1, 3, 5, 7);
  /INT is any enabled latch.
- **Keyboard (B5)**: the row is the low four bits written; reading gives that row's keys, active low. Bits 4-7 are the
  printer strobe, the tape monitor and the two tape remotes (the core takes REMOTE 1 as the motor).
- **Sound**: the three tone counters and the noise at 250 kHz, with every change of the panned output handed
  to `StereoSynth` as a band-limited step.
  - Tone periods are 12 bits (250 kHz / (n + 1) half-periods). A7 bits 0-2 hold a tone in sync (low, stopped);
    bits 3 and 4 turn the left or right output into a D/A of A8's or AC's value.
  - **Tone distortion** (A1/A3/A5 bits 4-5): none (the flip-flop toggles), or the output sampled from the
    4-bit, 5-bit, or 7-bit polynomial counter at each counter overflow. The counters run continuously at
    250 kHz, so a tone period that is a multiple of a counter's `2^n - 1` length samples one value (silence).
  - **Tone high-pass filter** (bit 6): tone 0 is cleared by tone 1's falling edge, tone 1 by tone 2's and tone
    2 by the noise's. **Ring modulator** (bit 7): XNOR with tone 2 (tone 0), the noise (tone 1) or tone 0
    (tone 2), after the filter.
  - **Noise** (A6): clocked at 31.25 kHz or by tone 0/1/2 (bits 0-1); polynomial length 17, 15, 11 or 9
    (bits 2-3); bit 4 swaps the 7-bit and variable counters between the tones and the noise; low-pass (bit 5,
    re-sampled on tone 2's falling edge), high-pass (bit 6, cleared on tone 0's) and ring modulation with tone
    1 (bit 7).

## Polynomial-counter decisions

The documentation does not pin down a few details; the choices here are:

- **Operation.** The counters shift left; the new bit 0 is the XOR of the two taps the notes give (4-bit 3/2,
  5-bit 4/2, 7-bit 6/5, 9-bit 8/4, 11-bit 10/8, 15-bit 14/13, 17-bit 16/13) and is the counter's output. All
  are maximal: the sequence is `2^n - 1` long and the all-zero state is never entered.
- **Seeding.** Reset loads every counter with all ones, the notes' best guess for power-on. Any non-zero seed
  gives the same sequence; the states are saved in the savestate.
- **Registered timing.** The cross-coupled filters and ring modulators are evaluated once per 250 kHz tick on
  the previous tick's channel levels, so a feedback loop (tone 0 ↔ tone 2, tone 1 ↔ the noise) has a settled
  value and the model is deterministic. The few-microsecond delay is inaudible.
- **Length changes.** Changing the variable counter's length masks it to the new width on the next clock.

## Tests

`tests/dave_tests.cpp` (`[dave]`): paging and read-back; the keyboard row; the interrupt latches, enables and
acknowledges for 50 Hz, 1 Hz and INT1; the 1 kHz and tone-clocked selectable interrupt; a tone in the synth;
and the sound's distortion (each counter's sampled pattern, and the silence at a multiple of its length), the
7-bit/variable swap, the tone high-pass filter and ring modulator, the noise's `2^n - 1` lengths, its tone
clock sources, its low-pass and high-pass filters and its ring modulator.
