<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Flux stream helpers

Converts flux intervals into MFM cells, selects the best revolution in a multi-pass
capture and packs or unpacks sets of KryoFlux and HxC-style track stream files. The data
separator can also give the track's timing table: the time from the index at every 64th cell
(`MfmTrack::kTimingStride`), so a sector written at another speed keeps its real length.

`nominal_cell_time` tells double density from high by the intervals, and the separator carries part of each
transition's error over to the next interval. `with_flux_extensions` and `merge_flux_streams` are what a core's slot
needs to take these formats (`docs/flux-formats.md`). It is an original Vitrine implementation of the
shared stream and data-separator operations; no third-party source is named in this
folder.

When an 80-cylinder flux capture repeats a 40-track disk in each pair of cylinders, and the
sector headers support that pattern, the disk keeps every second cylinder.
