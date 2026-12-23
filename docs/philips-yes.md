# Philips :YES

Not offered. Looked at on 2026-12-23, with the other 80186 machines.

## Why not

- **No software is here, or known to be kept.** It ran its own DOS Plus and MS-DOS from its own 720K disks, and none of them is in
  TOSEC's or MAME's collections. A PC's disks don't start on it: the ROM and the hardware aren't a PC's.
- **MAME's driver doesn't work**, so there is nothing to compare with: it has the memory, the ROMs and a few of the chips.

A machine that starts and then asks for a disk nobody has isn't worth offering.

## What is known

| Part | |
|---|---|
| Processor | 80186, 8 MHz |
| Memory | 128K to 640K; ROM at F0000h |
| Serial port, timers, interrupts | Intel 8256 MUART at port 400h |
| Disks | WD2793 at port 480h, two 3.5-inch drives |
| Picture | HD6845 at ports 500h and 502h |
| ROMs | MAME's `yes` set: two of 32K and one of 8K |

The 80186, the WD2793 and the 6845 are here; the 8256 isn't. The boards of the RM Nimbus and the Compis
(`src/cores/shared/i80186_unit.h`) are the place to start from.

## What would change this

A system disk. If one turns up, this machine is about as much work as the Compis was.
