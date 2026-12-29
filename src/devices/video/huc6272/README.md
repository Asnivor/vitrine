<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# HuC6272 "King"

The PC-FX's largest chip. It has 1M of memory in two banks and does four things with it:

- Four layers of background, as bitmaps or characters of 4 to 64K colours. A program of 16 steps says what is fetched in each group of eight
  dots, and a layer shows only what the program fetches for it. The first layer can be turned and scaled.
- The SCSI bus with the CD drive, by hand or as a transfer into its memory. The subcode comes in here too.
- The stream of packed pictures for the HuC6271, 16 lines at a time.
- Two channels of ADPCM samples for the HuC6230, with interrupts at the middle and at the end.

Ported from MAME @ db241df3f0 `src/devices/video/huc6272.cpp` (Wilbert Pol, Angelo Salese, BSD-3-Clause).

An address counts round within half a bank. Reading the status takes a line's interrupt back; the samples' goes when register 53h is read.

Not modelled: what the processor waits for the memory while the layers fetch. A line is drawn in one piece when it begins. Tests: `[huc6272]`.
