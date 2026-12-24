<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# SPS IPF

Reads SPS/IPF INFO, IMGE and DATA records and reconstructs MFM/FM track contents. It is used by
floppy cores that expose IPF, including the ZX Spectrum, Amstrad CPC, BBC Micro, Electron,
PCW, Sord M5 and Sorcerer. Vitrine's own implementation; no `Derived from:` line is present in
the source.

Of the nine machines an IPF can name, the tracks of eight are of three kinds, and the media tool reads the sectors of all: the PC's MFM
(Atari ST, PC, Amstrad CPC, Spectrum, SAM Coupé, Archimedes), FM (Atari 8-bit) and the Amiga's own. The ninth is the Commodore 64's GCR,
in blocks of raw cells. Checked with real images: Amiga, Atari ST, PC and Spectrum; the others only with images our tests make, or not
at all (SAM, Archimedes and Atari 8-bit have none here).
