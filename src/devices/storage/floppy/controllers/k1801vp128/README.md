<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# 1801VP1-128

The К1801ВП1-128, the floppy controller of the Elektronika BK (`src/cores/bk`), the DVK and the UKNC: a semi-custom gate
array with two registers, 177130 for control and status and 177132 for the data.

## Where it comes from

Written for Vitrine from facts in `github.com/1801BM1/k1801`, folder `128` (CC-BY 3.0), and in MAME's device
(`src/devices/machine/1801vp128.cpp`, BSD-3-Clause, Sergey Svishchev). What a driver expects of it was checked against
the code of the BK's disk ROM.

## What it does

- It passes MFM cells to and from a `FloppyDrive`'s track, 2 us each at 300 rpm, and moves a word every 32 cells.
- Setting and clearing bit 8 of 177130 makes it look for `A1` with its missing clock; the first word it then gives begins
  with that `A1`. From there on it hands out words without end, through gaps and splices, as the driver expects: it reads
  them to find the zeros before a mark.
- Writing 177132 starts writing, low byte first. A word that comes too late makes the chip write the CRC, then zeros.
  Reading 177132 ends it.
- The status bits TR0, RDY, WPR and IND are the drive's lines. RDY is set while a disk turns.

## Not modelled

The phase-locked loop: every cell is where the track has it. The real one can lock onto the wrong phase and miss a mark
that follows anything but zeros. Precompensation (bit 10) has no effect.

## The boards

`Wiring` says what a board makes of the select bits: on the BK each is a drive's line; the UKNC decodes them into one of
four drives, inverted (3 is the first), and takes the number only while bit 10 is set (its ROM's table at 135406, and
UKNCBTL).
