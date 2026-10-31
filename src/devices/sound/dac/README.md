<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# 8-bit DAC

A digital-to-analogue converter on a printer port: the byte written is the output level, unsigned, with &80 the
middle. Sample players drove these from the CPU, a byte at a time. The SAM Coupé's EDdac and SAMdac are stereo,
two channels behind one port; a mono DAC takes every byte.

**Written from:** the protocol as SimCoupe's `Base/Parallel.cpp` (GPL-2.0-or-later, Simon Owen) drives its
DACs, described there and in the SAM's technical manual; Vitrine's own code, nothing ported.

## The model

- `Dac8` keeps a level per channel and puts each change into the machine's stereo synth at the cycle it was
  written, as the beeper does, so the band-limited synthesis shapes it.
- Full scale at volume 100 is a third of the 16-bit range, as the beeper's.
- A volume change takes effect at the next byte: the step into the synth is measured from what was last put in.
- The state holds both channels' levels.

The SAM core decodes its two printer ports (`cores/samcoupe`): the data port's writes are the byte; on a stereo
DAC, a change of the control port's strobe (bit 0) sends the byte to the left channel (strobe set) or the right
(strobe clear).

Also used for the ZX Spectrum's SpecDrum (port &DF), Covox and Soundrive (`cores/zxspectrum`), and the CPC's
Amdrum (any port &FFxx, `cores/amstradcpc`).

## Tests

`tests/dac8_tests.cpp`: a square wave on the left channel leaves the right silent; a mono DAC moves both.
