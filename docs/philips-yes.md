# Philips :YES

Not offered. Looked at on 2026-12-23, with the other 80186 machines.

## Why not

- **No software is here.** The local collections have no disk for it and MAME has no software list. The machine isn't a PC (its
  chips and ports are others), so a PC's system disk can't be expected to start; that wasn't tried.
- **MAME's driver doesn't work**, so there is nothing to compare with: it has the memory, the ROMs and a few of the chips.

A machine that starts and then asks for a disk nobody has isn't worth offering.

## What is known

| Part | |
|---|---|
| Processor | 80186, 8 MHz |
| Memory | RAM from 0 to AFFFFh in MAME's driver; ROM at F0000h |
| Serial port, timers, interrupts | Intel 8256 MUART at port 400h |
| Disks | WD2793 at port 480h |
| Picture | HD6845 at ports 500h and 502h |
| ROMs | MAME's `yes` set: two of 32K and one of 8K |

The 80186, the WD2793 and the 6845 are here; the 8256 isn't. The boards of the RM Nimbus and the Compis
(`src/cores/shared/i80186_unit.h`) are the place to start from.

## What would change this

A system disk. If one turns up, the 8256 and the board are what is to be written.
