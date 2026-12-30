<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Ricoh RP2C33, the sound

`Rp2c33Sound`: the voice that Nintendo's Disk System adds to the Famicom. A wave of 64 steps of six bits, an envelope for its loudness, and a table
of 32 steps that bends its pitch, with an envelope for how far. From MAME's `src/devices/sound/rp2c33_snd.cpp` (BSD-3-Clause; cam900, Brad Smith,
Brezza), with the adapter's low-pass filter at 2 kHz added. The console calls `tick()` in each cycle of its processor's; `level()` goes to
`kMost`. The chip's disk interface and its timer are in `src/cores/nes/disk_system.*`. `tests/` has `[rp2c33]`.
