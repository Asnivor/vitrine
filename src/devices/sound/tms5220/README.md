<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Texas Instruments TMS5220 and TMS5200/CD2501E

The voice synthesis processor in Acorn's speech system for the BBC Micro Model B (TMS5220) and in the TI-99/4A
Speech Synthesizer (TMS5200, also marked CD2501E/TMC0285). It does linear-predictive speech: a frame every 25 ms
of energy, pitch and ten reflection coefficients, interpolated eight times a frame, and a chirp (voiced) or noise
(unvoiced) source through a ten-stage lattice filter. The analog output is 8 bits, one sample every 80 chip
clocks (8 kHz at 640 kHz). The speech comes from a TMS6100 speech ROM (`../tms6100`, the Speak command) or from
a 16-byte FIFO the host fills (Speak External). The chip is in `tms5220.{h,cpp}`.

**Host side.** /RS and /WS are active low. A read or write starts when its line falls: /READY goes high again 16
chip clocks later, once the byte has been taken or the status latched (`io_clock()` counts the clocks). /INT goes
low when talk status falls, or when the FIFO's buffer-low or buffer-empty flag goes active; a status read clears
it. The status byte has TS (bit 7), BL (bit 6) and BE (bit 5). Commands: Read Byte &10, Read and Branch &30, Load
Address &4n (five nibbles, least significant first), Speak &50, Speak External &60, Reset &70.

**Variants.** The chip variant is chosen at construction with `Tms5220::Variant`: `kTms5220` is the default (the
BBC Micro and EXL 100 users are unchanged) and `kTms5200` is the TMS5200/CD2501E, which only the TI-99/4A uses.
Both have a 6-bit pitch index (64 entries), the same 4-bit energy table, chirp table, interpolation shifts
(divide by 8, 8, 8, 4, 4, 2, 2, 1), interpolation reload 0 (neither has the 5220C/CD2501ECD rate control), frame
format and 52xx host interface. They differ only in the pitch table and the ten K tables. MAME's `CD2501E`
device is the same variant as its `TMS5200` (`TMS5220_IS_CD2501E == TMS5220_IS_5200`).

`tms5220_clocked.h` puts the chip on a machine's bus. It runs the chip clock against the CPU's cycles, counts the
/READY timer in chip clocks, and steps each sample into the machine's stereo synth at the cycle it falls. The
level is 7/16 of the chip's range: MAME mixes the BBC's speech at half scale beside the SN76489's four channels.

## Where it comes from

- **Ported from MAME's `src/devices/sound/tms5220.cpp`** (BSD-3-Clause, copyright-holders Frank Palazzolo, Aaron
  Giles, Jonathan Gevaryahu, Raphael Nabet, Couriersud, Michael Zapf; commit d0f1c15a), with the TMS5220's tables
  and the TMS5200/CD2501E's pitch and K tables from `tms5110r.hxx` (2d5bb2dc): the decapped energy, pitch, LPC
  and chirp ROMs (`TI_5220_PITCH`/`TI_5110_5220_LPC` and `TI_2501E_PITCH`/`TI_2801_2501E_LPC`). Only these two
  variants are kept, with MAME's defaults: the analog pin, the fast start (TALK set with SPEN) and the patent's
  stepwise interpolation. The licence is in `licenses/MAME-tms5220-BSD-3-Clause.txt`, and THIRD-PARTY-NOTICES
  has its row.
- **The /READY timing** is MAME's: 16 clocks for every command. The chip's real time differs by command (Read Byte
  and Reset take 60 to 140), which isn't modelled.
- **No speech ROM.** On a board without one the data pin reads as ones, where MAME reads zeros. The Micro-Professors'
  programs write a few bytes too many after a word; when one of them is a Speak command, zeros would be silent frames
  without end, and ones are a stop frame. It is worked out from those programs, not from a data sheet.
- **Tests:** `tests/tms5220_tests.cpp`. They need no speech ROM: Load Address and Read Byte use a synthetic VSM
  image, Speak External uses hand-made frames, and one test decodes the same two frames and stop frame with both
  variants' pitch and K tables.
