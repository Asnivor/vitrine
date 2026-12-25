<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Pseudo-VIA

The part of the Macintosh IIci's RBV and the LC's V8 that stands in for the second VIA: port B, a configuration register
(the memory's size), the slots' interrupt lines with the picture's own, the interrupt flags and enables, and the video
register with the monitor's sense lines in it. `Model::kV8` takes the sound chip's interrupt as a level, `kRbv` as an
edge.

**Ported from** MAME's `src/mame/apple/pseudovia.cpp` (BSD-3-Clause, R. Belmont).

**Different from MAME:** a flag that isn't enabled is still there to be read; port B reads back what was written.

**Tests:** `tests/pseudovia_tests.cpp`.
