<!-- SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# reSIDfp sample resampling

Pass-through, zero-order, two-pass and windowed-sinc resamplers for the reSIDfp SID
emulation. They convert the SID's filtered output to the host audio rate. Ported from
libresidfp `src/resample/*` at c179138.

Used by the C64 core's SID implementation. The conversion remains fixed-point or
integer where the source does so. The sinc resampler steps in 2^-24ths of a cycle where the source has
1024ths, which made up to 0.035% too much sound: over a second an hour. No additional filtering or channel mixing is added
by this folder.
