# DVK

Core id `dvk`: the ДВК-3 (диалоговый вычислительный комплекс), the Soviet Union's PDP-11 for a desk. It is a box of cards on
a Q-bus: a processor, a terminal, a disk controller, graphics. It runs RT-11, called ОС ДВК or РАФОС there.

## 1. Status

Written 2026-12-24. **Not compiled or run yet**: everything below comes from reading, and this section will say what works.

## 2. The hardware as emulated

- **Processor board, MC1201.02.** An 1801VM2 at 8 MHz with 56K of RAM. In the HALT mode the processor sees another address
  space: its console's program in ROM at 140000 and 8K of RAM of its own at 160000. The board's switches, which RSEL reads,
  say what to do at power-on; two of their settings are offered (`start`).
- **Timer.** 50 Hz on the EVNT line, vector 100. A switch turns it off.
- **Console line.** 177560 to 177566 at 9600 baud, vectors 60 and 64.
- **Terminal, KSM.** A VT52 on a card with its own 8080, which runs its own two ROMs here. 80 by 24 characters and a status
  line, 800 by 275 dots at 15.4 MHz, 50 pictures a second.
- **Keyboard, MS 7004.** It talks as DEC's LK201 does. Its processor's ROM isn't here, so the codes are made by the core.
- **Disks, KMD (RT-11's MY).** 172140 and 172142, vector 170. Two of its four drives: 80 cylinders, 2 sides, 10 sectors of
  512 bytes. See the [controller's README](../src/devices/storage/floppy/controllers/kmd/README.md).
- **Graphics, KGD.** 400 by 286 dots over the text, reached a byte at a time at 176640 to 176646.

There is no sound: neither the processor's board nor the terminal's ROM drives a speaker.

## 3. Using it

- A system disk in drive A starts by itself. Without one the ROM waits for a disk, as the machine does.
- RT-11: `DIR` lists the disk, `RUN NAME` or `R NAME` starts a program.
- "Console" in the settings stops in the ROM's console: an address and `/` opens a word, `address G` starts a program,
  `B` starts a disk. The Halt button goes there from a running program and `P` goes back.

## 4. Media

| Files | What they are |
|---|---|
| `.dsk`, `.img` | 819,200 bytes, the sectors in their order. A changed disk is saved the same way. |

The media tool lists and extracts the files of RT-11 disks. The shelf knows a DVK's system disk by the controller's address
in its boot block, which tells it from the UKNC's.

## 5. Estimates

- **Memory's speed.** The processor is timed as if its RAM never held it up.
- **Where the graphics are over the text.** Their last lines are taken to be the same, as in dvk-fpga.
- **The keyboard's repeat**, and how often the cursor blinks.
- The keys' places on the MS 7004 follow DEC's LK201, of which it is a copy.

## 6. Open

- **DVK-1 and DVK-2** (MC1201.01, an 1801VM1). Their terminal was a separate one, the 15IE-00-013, and the DVK-2 has RX01
  drives. Neither the terminal's ROMs nor a system disk for those drives has been found.
- The hard disk, the second serial port and the printer's port.

## 7. Sources

- The ROMs themselves: K1801RE2-279, and the KSM's, whose key table the keyboard's codes come from.
- MAME's `dvk_ksm.cpp` (BSD-3-Clause), dvk-fpga (AGPL-3.0, read for facts), simh-dvk's `pdp11_kmd.c` (GPL-2.0-or-later,
  read for facts), and RT-11's MY.SYS.
