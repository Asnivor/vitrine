<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# ZX Spectrum snapshots and recordings (.sna, .z80, .szx, .rzx)

`zx_snapshot.*` reads the three snapshot formats, and writes `.z80` and `.szx`: registers, memory by bank, and the
paging and sound state that a file records. A format is known by what holds together, not by the name alone.

`rzx.*` reads and writes input recordings: a snapshot, then for each frame the number of opcodes fetched before its
interrupt and every value that the processor read from a port. Played back, the reads give the recorded values and the
interrupt comes after the recorded number of fetches.

Vitrine's own, from the public descriptions of the formats; it was in the `zxspectrum` core.
