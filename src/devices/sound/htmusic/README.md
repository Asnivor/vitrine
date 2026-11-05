<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Hybrid Technology music synthesiser

The digital synthesiser of the Music 500 (Acorn's ANV02), Hybrid's Music 5000 and the Music 3000 expander, on the
BBC Micro's 1 MHz bus. It is a 6 MHz DSP running sixteen channels in turn, eight clocks each, so each channel once
every 128 clocks: a stereo sample at 46,875 Hz. Each channel has:
- **a 24-bit phase accumulator,** stepping through one of fourteen 128-byte waveforms in a 2K wave RAM that the host
  writes;
- **an amplitude,** added in the log domain in one 8-bit adder;
- **a 12-bit antilog,** as the Am6070 DAC gives it;
- **a pan position** of seven steps.

Each channel has two register sets. A channel with modulation set switches to the second set when its wave is
positive or its accumulator carries, which is how Ample's "synchronisation" and ring-modulated instruments work.
The registers are in the wave RAM's top page (&700-&7FF): per register set, the frequency (three bytes; bit 0 of
the low one disables the channel), the waveform, the amplitude and the control byte (modulate, invert, pan). The
chip is in `htmusic.{h,cpp}`.

The machine (the BBC core) decodes the bus. A write to FRED's &FCFF sets the page; JIM (&FD00-&FDFF) then writes
wave RAM page `(page >> 1) & 7` when the page's top nibble is 3. It runs the DSP against its CPU's cycles and
steps the left and right samples into its synth.

## Where it comes from

- **Ported from MAME's `src/devices/bus/bbc/1mhzbus/m5000.cpp`** (`htmusic_device`; BSD-3-Clause,
  copyright-holder Nigel Barnes, thanks to Darren Izzard; commit d0f1c15a). MAME steps it a clock at a time;
  here a channel's eight steps are taken together, the same arithmetic in the same order. The antilog table is
  computed in integers: it is the datasheet's formula, exactly. The licence is in
  `licenses/MAME-m5000-BSD-3-Clause.txt`, and THIRD-PARTY-NOTICES has its row.
- **Tests:** `tests/htmusic_tests.cpp`. They cover the antilog levels, panning, the disable bit, underflow and
  the state.
