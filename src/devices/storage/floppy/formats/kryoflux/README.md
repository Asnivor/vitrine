<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# KryoFlux stream

Reads KryoFlux one-track `.raw` streams, including index pulses and flux counts, and supplies the
shared floppy loader with a decoded track. It is used by cores accepting KryoFlux-backed
`raw` flux stream sets. Vitrine's own implementation; no `Derived from:` line is present in the
source.
