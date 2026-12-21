<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# SuperCard Pro

Reads `.scp` flux-reversal images and reconstructs stable sectors and weak bits across
revolutions. It is used by cores that expose `scp`, including the ZX Spectrum, Amstrad CPC,
BBC Micro, Electron, Dragon, Oric, PCW, Sorcerer and Sharp X1. Each track keeps its cells'
timing from the chosen revolution (`MfmTrack::timing`), so a controller that reads at the disc's
pace (the WD1793's `paced_reads`) sees a sector written slow take longer, as XZR's protection
measures. Vitrine's own implementation; no
`Derived from:` line is present in the source.
