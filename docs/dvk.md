# DVK

Core id `dvk`: the ДВК-1, ДВК-2 and ДВК-3 (диалоговый вычислительный комплекс), the Soviet Union's PDP-11 for a desk. They
are boxes of cards on a Q-bus: a processor, a terminal or the line to one, a disk controller, graphics. The DVK-2 and DVK-3
run RT-11, called ОС ДВК or РАФОС there.

## 1. Status

All three models run real software since 2026-12-24, checked by their pictures. Nothing was compared with a real machine.

| Model | What ran |
|---|---|
| DVK-1 | BASIC and FOCAL in ROM, a sum in each; the console; the terminal's beeper |
| DVK-2 | RT-11SJ V05.01 from an RX01 disk: `DIR`, deleting and copying a file |
| DVK-3 | RT-11SJ V05.01 from an 800K disk, copying a file and running the copy; Tetris, Xonix, Chess; with graphics Land (played), Lands, Garden and Digger; BASIC |

`ZMEJ` on the DVK-3's disk shows a black picture for as long as it was left running (four minutes): open.

## 2. The DVK-3's hardware as emulated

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

### The DVK-1 and DVK-2

- **Processor board, MC1201.01.** An 1801VM1 with 56K of RAM and one address space. The console's program (K1801RE2-000) is
  at 160000; two bits of 177716 say how much of it answers, and the part at 173000 that starts a disk always does. The console
  has 64 bytes of RAM at 177600. Bits 0 and 1 of 177716 are switches, which say what to do at power-on (`start`).
- **BASIC or FOCAL in ROM**, 8K at 140000 in place of that much RAM (`rom`). The console's third way of starting finds the ROM
  by writing to it, which only works because the 1801VM1's status sends the bus error to the console and not through vector 4.
- **Timer.** 50 Hz on IRQ2, vector 100.
- **Terminal, 15IE-00-013.** A separate one on the desk, whose processor is a board of TTL chips. It runs its own ROM here and
  makes its picture line by line: 80 by 24 characters and a status line, with a beeper. Its keyboard, the 15ВВВ-97-006, has a
  PROM that isn't here; its contents are printed in MAME's source.
- **Disks, RX01 (RT-11's DX), the DVK-2 only.** 177170 and 177172, vector 264: two 8-inch drives of 256K. See the
  [controller's README](../src/devices/storage/floppy/controllers/rx01/README.md).

## 3. Using it

- The DVK-1 starts BASIC (`rom` chooses FOCAL). BASIC gives its name and waits: Enter takes its usual set-up, anything else
  makes it ask about its functions and memory first.
- The DVK-2 waits for a system disk in drive A. Leave the ROM out (`rom` "None") when starting RT-11: it takes the ROM for
  memory.
- A system disk in drive A starts by itself. Without one the ROM waits for a disk, as the machine does.
- RT-11: `DIR` lists the disk, `RUN NAME` or `R NAME` starts a program.
- "Console" in the settings stops in the ROM's console: an address and `/` opens a word, `address G` starts a program,
  `B` starts a disk. The Halt button goes there from a running program and `P` goes back.

## 4. Media

| Files | What they are |
|---|---|
| `.dsk`, `.img` | the DVK-3's: 819,200 bytes, the sectors in their order |
| `.dsk`, `.img` | the DVK-2's: 256,256 bytes, the 77 tracks' sectors as they lie on the disk |

A changed disk is saved the same way.

The media tool lists and extracts the files of RT-11 disks. The shelf knows a DVK's system disk by the controller's address
in its boot block, which tells it from the UKNC's.

## 5. Estimates

- **Memory's speed.** The processor is timed as if its RAM never held it up.
- **Where the graphics are over the text.** Their last lines are taken to be the same, as in dvk-fpga.
- **The keyboards' repeat**, and how often the KSM's cursor blinks.
- **The MC1201.01's clock**, 5 MHz, which is the 1801VM1's own limit; no document of the board was at hand.
- **The 15IE**: an instruction a clock, and the beeper's pitch and lengths, are MAME's. The places of its keys to the right of
  the letters come from the order of the contacts, not from a photograph.
- The keys' places on the MS 7004 follow DEC's LK201, of which it is a copy.

## 6. Open

- **A disk that a DVK-2 really used.** None was found. The one that the tests start was put together from the files of a
  DVK-3's RT-11 disk, with its monitor and DX.SYS.
- The switches on the 15IE's keyboard (display controls, half duplex, off line) are fixed as they are for a computer.
- The hard disk, the second serial port and the printer's port.

## 7. Sources

- The ROMs themselves: K1801RE2-279, and the KSM's, whose key table the keyboard's codes come from.
- MAME's 15IE terminal (BSD-3-Clause, ported) and `dvk_ksm.cpp`, dvk-fpga (AGPL-3.0, read for facts), simh-dvk's `pdp11_kmd.c` (GPL-2.0-or-later,
  read for facts), and RT-11's MY.SYS.
