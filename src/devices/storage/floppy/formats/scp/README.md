<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# SuperCard Pro

Reads `.scp` flux-reversal images and reconstructs stable sectors and weak bits across
revolutions. Every core with a drive for IBM's FM or MFM takes it
(`docs/flux-formats.md`). When the first two revolutions agree and nothing in them is unreadable, the others are left out. Each track keeps its cells'
timing from the chosen revolution (`MfmTrack::timing`), so a controller that reads at the disc's
pace (the WD1793's `paced_reads`) sees a sector written slow take longer, as XZR's protection
measures. Vitrine's own implementation; no
`Derived from:` line is present in the source.
