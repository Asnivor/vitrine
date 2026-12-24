<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Atari TT030

**Status, 24 December 2026.** Built and being tested. EmuTOS and TOS 3.06 reach their desktops, in colour and on the
TTM195, and a GEM program runs from an ACSI and from a SCSI disk. Atari's own TT field diagnostic passes the ROM and the clock; its RAM,
floppy and SCSI tests have not been run to the end.
Programs start from a program disk and from a SCSI disk too. TOS 3.01 and 3.05 have not been found.

`atari030` is a core beside [`atarist`](atarist.md), not a model of it: the ST core counts an 8 MHz 68000's cycles
against its shifter, and nothing of that holds for a 32 MHz 68030 with caches and memory of its own. It takes the ST core's
parts as they are: the keyboard, the floppy controller and DMA chip, ACSI, the DMA sound, the ports, the System Control
Unit. The [Falcon030](falcon030.md) is a third core, with a processor bus and a video chip that have little to do with
the TT's.

| Model | Processor | RAM | System ROM |
|---|---|---|---|
| `tt030` | 68030 and 68882, 32 MHz | 2, 4 or 10 MB of ST RAM, 0 to 64 MB of TT RAM | 3.06, EmuTOS 1.4 |

## Running the machine

- **TOS** (`rom`): 3.06 in five languages (`language`), or EmuTOS, which is in the tree. TOS 3.01 and 3.05 were not to hand,
  and are not offered.
- **Monitor** (`monitor`): the colour monitor shows every mode but TT high; the TTM195 shows TT high alone. As on the
  machine, the plug decides, and a change needs a restart.
- Port 0 takes the mouse or a second joystick, port 1 the first joystick; the keys are the ST's.

### Media

| Slot | What it takes |
|---|---|
| `drive_a`, `drive_b` | 3.5-inch floppies to 1.44 MB: ST, MSA, DIM, STX, IPF, SCP, HFE. Drive A also takes a program alone (`.prg`, `.tos`), on a disc made for it with the program in its AUTO folder |
| `hard_disk`, `hard_disk_2` | ACSI disks, raw images (`.hd`, `.ahd`, `.img`) |
| `cartridge` | to 128 KB (`.rom`, `.bin`, `.stc`) |
| `scsi_disk`, `scsi_disk_2` | SCSI disks 0 and 1, raw images or HDF |

EmuTOS reads hard disks by itself. Atari's TOS loads a driver from the disk, so the image must have one. Vitrine has none of
its own, and no host folder as a drive. `vitrine-cli media create` makes empty disks ("Atari ST hard disk").

Nothing has to be typed: TOS runs what is in the disk's AUTO folder, and the rest starts from the desktop.

## Hardware and timing

Everything counts the board's one crystal, 32.084988 MHz, at which the processor runs; the 8 MHz side is a quarter of it.

- **Processor**: Moira's 68030 with its caches, MMU and 68882, one instruction at a time. Its bus cycles are two clocks;
  the board adds its waits.
- **ST RAM** is shared with the shifter in turns of eight clocks: an access waits for the processor's turn. **TT RAM** is
  the processor's alone: five clocks to an access, one more for each longword of a burst. The ROM takes six. *These three
  are estimates from the hardware manual's figures; no measured program has confirmed them.*
- **Shifter** (`tt_video`): ST low, medium and high, TT low (320 x 480 in 256 colours), TT medium (640 x 480 in 16) and TT
  high (1280 x 960), from a palette of 4096 or 256 greys. Colour lines are 1016 clocks, 526 to a field (31.6 kHz, 60 Hz);
  TT high's 448 clocks, 1002 to a field (71.6 kHz, 71.5 Hz). A line is drawn at its start, with the palette of that moment.
- **SCSI**: an NCR 5380 with a DMA channel of its own, which moves longwords and leaves an odd end in its residue
  register.
- **Interrupts** go through the System Control Unit: the two MFPs and the Z8530 on levels 6 and 5, the blanks on 4 and 2.
- **Clock and settings**: the MC146818 and its 50 bytes, set at power-on to the language, the keyboard and TT medium. The
  date is always 4 January 1993, as nothing in a core may read the PC's clock.

## Open items

- The memory waits above, and the border's colour in the TT's own modes, are unmeasured.
- The Z8530 has nothing plugged into it, its DMA registers only keep what is written, and the VME slot is empty.

## Sources and licences

| Source | Licence | Use |
|---|---|---|
| Hatari 2.6.1 `video.c`, `ioMemTabTT.c`, `stMemory.c`, `ncr5380.c`, `nvram.c`, `clocks_timings.c` | GPL-2.0-or-later (each file's header) | what the registers do. `src/cpu/` was not opened |
| EmuTOS 1.4 source | GPL-2.0-or-later | how a system sets the machine up |
| MAME `atarist.cpp` | BSD-3-Clause | the ROMs' checksums |
| Atari's TT030 Hardware Reference Manual | a manual | the memory map and the SCSI DMA |
