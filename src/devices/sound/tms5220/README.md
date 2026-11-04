<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Texas Instruments TMS5220

The voice synthesis processor in Acorn's speech system for the BBC Micro Model B. It does linear-predictive
speech: a frame every 25 ms of energy, pitch and ten reflection coefficients, interpolated eight times a frame,
and a chirp (voiced) or noise (unvoiced) source through a ten-stage lattice filter. The analog output is 8 bits,
one sample every 80 chip clocks (8 kHz at the BBC's 640 kHz). The speech comes from a TMS6100 speech ROM
(`../tms6100`, the Speak command) or from a 16-byte FIFO the host fills (Speak External). The chip is in
`tms5220.{h,cpp}`.

**Host side.** /RS and /WS are active low. A read or write starts when its line falls: /READY goes high again 16
chip clocks later, once the byte has been taken or the status latched (`io_clock()` counts the clocks). /INT goes
low when talk status falls, or when the FIFO's buffer-low or buffer-empty flag goes active; a status read clears
it. The status byte has TS (bit 7), BL (bit 6) and BE (bit 5). Commands: Read Byte &10, Read and Branch &30, Load
Address &4n (five nibbles, least significant first), Speak &50, Speak External &60, Reset &70.

`tms5220_clocked.h` puts the chip on a machine's bus. It runs the chip clock against the CPU's cycles, counts the
/READY timer in chip clocks, and steps each sample into the machine's stereo synth at the cycle it falls. The
level is 7/16 of the chip's range: MAME mixes the BBC's speech at half scale beside the SN76489's four channels.

## Where it comes from

- **Ported from MAME's `src/devices/sound/tms5220.cpp`** (BSD-3-Clause, copyright-holders Frank Palazzolo, Aaron
  Giles, Jonathan Gevaryahu, Raphael Nabet, Couriersud, Michael Zapf; commit d0f1c15a), with the TMS5220's tables
  from `tms5110r.hxx` (2d5bb2dc): the decapped energy, pitch, LPC and chirp ROMs. Only the TMS5220 is kept, with
  MAME's defaults: the analog pin, the fast start (TALK set with SPEN) and the patent's stepwise interpolation.
  The licence is in `licenses/MAME-tms5220-BSD-3-Clause.txt`, and THIRD-PARTY-NOTICES has its row.
- **The /READY timing** is MAME's: 16 clocks for every command. The chip's real time differs by command (Read Byte
  and Reset take 60 to 140), which isn't modelled.
- **Tests:** `tests/tms5220_tests.cpp`. They need no speech ROM: Load Address and Read Byte use a synthetic VSM
  image, and Speak External uses hand-made frames.
