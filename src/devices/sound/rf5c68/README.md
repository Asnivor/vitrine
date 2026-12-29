<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Ricoh RF5C68 PCM sound source

Eight PCM channels over 64 KB of wave memory: the Fujitsu FM Towns' sampled sound (and Sega's System 18 and Mega-CD, whose
RF5C164 has a wider output).

Ported from MAME `src/devices/sound/rf5c68.cpp` and `.h` by Olivier Galibert and Aaron Giles (BSD-3-Clause): the registers,
the sample fetch and loop, and the 10-bit output. Changed here:

- Time is the chip's clock (8 MHz in the FM Towns); one sample is 384 clocks, and goes to the synth as a step.
- The interrupt is the FM Towns': a flag for each 8 KB, set as a channel leaves a 4 KB bank or finds a stop code in its
  last byte. This, and finding stop codes that a high pitch would step over, is what Tsugaru (CaptainYS, BSD-3-Clause)
  worked out from Towns software.
- Wave memory is FF at power-on: Chase H.Q. relies on it.

`Part::Rf5c164` is the Mega-CD's: 16 bits go out, the channels' addresses can be read, a channel goes back to its start while
the chip is off as well as while the channel is, and a stop code that the pitch steps over isn't found. That is as krikzz
has it in his Mega-CD for FPGA (`pcm.sv` in krikzz/mega-ed-pub @ 80708bec1c, MIT), measured on the console.

Tests: `tests/rf5c68_tests.cpp`.
