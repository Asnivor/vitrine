<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Flux stream helpers

Converts flux intervals into MFM cells, selects the best revolution in a multi-pass
capture and packs or unpacks sets of KryoFlux and HxC-style track stream files.

Used by Amstrad CPC and ZX Spectrum disk loading, including flux-stream sets passed
to the shared floppy media model. It is an original Vitrine implementation of the
shared stream and data-separator operations; no third-party source is named in this
folder.
