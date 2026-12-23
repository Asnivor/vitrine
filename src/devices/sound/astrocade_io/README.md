<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Astrocade sound

`AstrocadeSound`: the music processor in the I/O chip of the Bally Astrocade (`src/cores/astrocade`): a master
oscillator, three square wave tones that divide it, a vibrato, and a noise generator that can bend the master
oscillator or be heard itself. The chip's other half, the keypad and the hand controls, is wiring and belongs to the
machine.

Ported from MAME's `src/devices/sound/astrocde.cpp` (Aaron Giles, Frank Palazzolo; BSD-3-Clause,
`licenses/MAME-usgames-BSD-3-Clause.txt`): the counters, the shift register's taps and the way the vibrato and the noise
are added. Each change of level is a band-limited step in the machine's `StereoSynth` at the cycle it happens.

`tests/astrocade_sound_tests.cpp`: a tone's period, silence at zero volume, the noise, and a state.
