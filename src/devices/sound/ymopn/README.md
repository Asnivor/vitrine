<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Yamaha OPN and OPNA

Wraps Aaron Giles' BSD-licensed ymfm. The machine supplies CPU clocks relative to the
frame start. Timers and BUSY use chip clocks. The wrapper batches native samples between
writes and at raster boundaries and mixes level changes into StereoSynth. SSG inputs
come from the host. OPNA reads rhythm firmware supplied at construction and has separate
ADPCM RAM. The board's analogue filters and external port outputs are omitted.
