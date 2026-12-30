<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Barcodes

`Barcode`: the number of a card or a package (EAN-13, UPC-A, EAN-8) with its check sum, and its bars, for a machine that sees them go by (Bandai's
Datach, in `src/cores/nes`). `BarcodeBattlerLine`: what Epoch's Barcode Battler II sends down its lead after a card, for the machines that it can be
connected to (the Famicom; the Super Famicom's interface box makes something else of it, in `src/cores/snes/controllers.cpp`).

Vitrine's own, from the standard's published tables (ISO/IEC 15420) and nocash's description of the lead's signal (fullsnes, "SNES Add-On Barcode
Transmission I/O"). The Barcode Battler itself isn't emulated: its program isn't dumped.

Tests: `tests/barcode_tests.cpp`, `[barcode]`.
