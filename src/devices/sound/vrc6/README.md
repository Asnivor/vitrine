<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Konami VRC6, the sound

`Vrc6`: two pulse voices with eight widths and sixteen loudnesses, and a sawtooth, in the cartridge chip of the Famicom's Akumajou Densetsu, Madara and
Esper Dream 2. Written from the description on nesdev.org. The board calls `tick()` once in each cycle of the processor's, and `level()` is what the
chip's six bits put out, from 0 to 61. The chip's banks and its interrupt counter are in `src/cores/nes`. `tests/` has `[vrc6]`.
