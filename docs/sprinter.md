# Sprinter

Core id `sprinter`: the Sprinter Sp2000 of 2000, by Ivan Mak and Peters Plus of St Petersburg. It is a Z80 machine with an FPGA for
everything round the processor, which can be a Spectrum, or a computer of its own with an operating system, Estex DSS.

## 1. Status

Written 2026-12-24 from MAME's driver. Since 2026-12-28 Estex DSS runs on it:

- DSS 1.60 starts from a floppy in the first drive with BIOS 2.17 to 3.06, to its menu, and its Flex Navigator runs. BIOS 2.13
  checks its settings by another rule, installs its defaults and looks in the second drive.
- A 64 MB hard disk with a later DSS starts with BIOS 3.06, to its file manager. With 3.04 and 3.05 the same disk ends in
  DSS's "Fatal error! Press RESET to restart." The shelf gives hard disk images the 3.06 preset for that reason.

Not tried: starting from a CD, tapes in the Spectrum's mode, a lone `.exe`, the Covox Blaster with real software.

Not there: cards for its two ISA slots, and the prototype Sp97.

## 2. The hardware as emulated

- **Clocks.** 42 MHz divided: 14 MHz dots, the processor at 21 or 3.5 MHz, the AY at 1.75 MHz. A line has 896 dots and a frame 320
  lines, or 312 as a Spectrum's.
- **Waits.** At 21 MHz, RAM, video RAM and ports have a turn in every six clocks. The fast RAM and the ROM don't wait.
- **Start.** The ROM's loader sends the logic its configuration, 4096 bytes of it written past the processor's first chip select, and
  the machine resets. The logic itself isn't emulated: the core knows the standard configuration, the game one, and those of BIOS
  2.13, 2.17 and 3.00, by their sums. Those three copy what is written to the Spectrum's screens to the video RAM even with the
  accelerator on, which is how those BIOS versions load their characters; from 3.03 on the BIOS turns it off first.
- **Ports.** All but the processor's own go through a table in RAM page &40 (the comment at the top of `sprinter.cpp`).
- **Picture.** 40 by 32 squares, each with its own mode, palette and place in the video RAM: 320 dots in 256 colours, 640 in 16, or
  characters. The marks for the interrupt are squares too.
- **Accelerator.** `LD r,r` opcodes turn the next access to memory into a line or a column of up to 256 bytes. The core does it at the
  first access and then holds the processor for as long as it takes.
- **Sound.** A 16-bit Covox Blaster with a buffer of 256 samples, an AY-3-8910 and a Spectrum's beeper.
- **Disks.** A WD1793 with 720K and 1.44M disks and TR-DOS's; two IDE cables, with a hard disk and a CD-ROM drive on the first.
- **Finding the density.** The BIOS starts a Read Address and changes the controller's speed under it every 0.17 s, for four turns. So
  a search that found nothing at one speed has to go on at the other.
- **Settings.** The BIOS keeps them in the clock's RAM, registers 0E to 1F, with a sum in 3F. A new machine here has the BIOS's own
  defaults with one change: the second choice of a system disk, after the hard disk, is the first floppy drive, not the
  second. DEL at the start opens the BIOS's setup.
- **Input.** An AT keyboard on the SIO's channel A, a serial mouse on B, a Kempston mouse, two Sega joypads.

## 3. Firmware

Seven BIOS versions, 2.13 to 3.06, are known by their SHA-1s ([firmware.md](firmware.md)). All are local only: no permission to
redistribute has been found.

## Open items

In the issue tracker, under [`core: sprinter`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+sprinter%22).
