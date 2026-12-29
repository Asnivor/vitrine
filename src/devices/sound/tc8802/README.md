<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Toshiba TC8802AF

The speech synthesiser in the Socrates' speech module: linear prediction (Toshiba's PARCOR) with ten coefficients, 10,000 samples
a second. It speaks from 8K of ROM of its own or from serial ROMs beside it, and reads both out to the computer.

- **Commands** (bits 0 to 5, taken as bit 7 rises): `00nnnn` the next four bits of an address, the lowest first; `01nnnn` of the
  condition; `10xxxx` read four bits, of which the first after another command brings nothing; `110xxx` speak; `111xxx` reset.
- **The condition:** bit 2 the serial ROMs, bit 3 the voice's source, bit 4 eight coefficients, bit 6 frames of 10 ms, bit 7 frames
  of 50 bits.
- **A frame:** a bit to repeat the coefficients, a bit to keep the pitch, five of energy; then seven of pitch and up to 42 of
  coefficients. All bits set end the speech, none are a pause.

**Source:** MAME's `src/devices/sound/tc8802.cpp` (pull request 16403, BSD-3-Clause, Jonathan Gevaryahu and Klaus Hotsummer), whose
authors worked all of this out from the consoles' programs, their speech data and a recording of a real console. The frames are
certain: every phrase ends where the next begins. The energy and the coefficients are estimates fitted to that recording, and the
interpolation and the sources follow the related T6721A.

**Not here:** the 64 phrases it can say without a computer, frames of 98 bits and the melody mode, which no known data uses.
