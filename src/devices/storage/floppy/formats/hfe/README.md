<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# HFE floppy images

Reads HFE v1, v2 and v3 cell streams, including two-sided interleaving, and passes tracks to the disk
controllers. Writes v1 too (`hfe_from_flux`), for a Gotek drive or another tool. It is used by the Sharp X1, ZX Spectrum, Amstrad CPC, BBC Micro, Electron, Dragon,
Oric, PCW and other cores with HFE in their disk media list. Vitrine's own implementation;
no `Derived from:` line is present in the source.

Also reads the HxC tools' MFM file (`.mfm`, `flux_from_hxc_mfm`), which holds the same cells in the other bit order and each
side by itself. Its rate and turning speed aren't used: the rate field of the FM Towns' disks says about 500 kbit/s and the
speed nothing. That file isn't written.

MFM never leaves more than three cells without a flux transition, and a drive reads a long stretch
without one as noise. So the reader marks a run of more than five weak and each read of it draws new bits, as a drive reads noise there. XZR's copy protection
depends on this: it reads one such sector eight times and expects the bytes to differ.
