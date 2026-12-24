<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Oki MSM5205

`Msm5205`: a converter of 3- and 4-bit ADPCM, which the RM Nimbus plays speech and samples with. Vitrine's own, from
Oki's data sheet; MAME's `msm5205.cpp` (BSD-3-Clause) was the second opinion on the pins' meaning.

The machine keeps the time: `sample_clocks()` says how long a sample lasts in the chip's own clock, and `sample()` makes
one. The mode with VCK as an input, and the 15.6 us between VCK's edge and the data being taken, aren't there.
