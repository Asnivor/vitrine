<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# HFE floppy images

Reads HFE v1/v2 cell streams, including two-sided interleaving, and passes tracks to the disk
controllers. It is used by the Sharp X1, ZX Spectrum, Amstrad CPC, BBC Micro, Electron, Dragon,
Oric, PCW and other cores with HFE in their disk media list. Vitrine's own implementation;
no `Derived from:` line is present in the source.

A run of more than three cells with no flux transition can't occur in MFM, so the reader marks it
weak and each read of it draws new bits, as a drive reads noise there. XZR's copy protection
depends on this: it reads one such sector eight times and expects the bytes to differ.
