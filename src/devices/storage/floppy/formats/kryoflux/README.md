<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# KryoFlux stream

Reads KryoFlux one-track `.raw` streams, including index pulses and flux counts, and supplies the
shared floppy loader with a decoded track. Every core with a drive for IBM's FM or MFM
takes them (`docs/flux-formats.md`). Vitrine's own implementation; no `Derived from:` line is present in the
source.
