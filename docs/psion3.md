# Psion Series 3, Siena, Workabout, HC and MC

The core `psion3` (`src/cores/psion3`): Psion's 16-bit computers that run EPOC, from the MC laptops of 1989 to the Series 3mx of
1998, and the Pocket Books that Acorn sold.

## Status

All 17 models start with every version of the ROM there is (31), with sound, Solid State Disks and their memory kept between
sessions. Typing in Word, installing a program from a disk, and switching off and on work. Of 44 Solid State Disks in MAME's
software list (local only) those tried on each family start by themselves: Vitrine types what is needed.

Open:

- **MC Missile** (a hobby game for the MC) starts, moves its missiles and asks for them to be drawn, but no window appears.
- The Series 3mx's sound volume: how the ROM sets it isn't known, so it is always full.
- No HC program pack is known; Psion's own test pack runs.
- The keys of the German, French, Italian and Russian ROMs have the English letters on the on-screen keyboard.
- The serial ports, the infra-red port, the Workabout's bar code reader, printers and modems aren't there.

## The machines

| Model (`model`) | Year | Processor | RAM | Display | Disks |
|---|---|---|---|---|---|
| MC 200 (`mc200`) | 1989 | 80C86, 7.68 MHz | 128K | 640 x 200 | 4 |
| MC 400 (`mc400`), MC Word (`mcword`) | 1989, 1992 | 80C86, 7.68 MHz | 256K | 640 x 400 | 4 |
| HC 100, 110, 120 (`hc100`...) | 1991 | V30, 3.84 MHz | 128K, 256K, 512K | 160 x 80 | 2 |
| Series 3 (`3`), Acorn Pocket Book (`pocketbook`) | 1991, 1992 | V30, 3.84 MHz | 256K | 240 x 80 | 2 |
| Series 3a (`3a`, and `3a2` with 2 MB) | 1993, 1995 | V30H in ASIC9, 7.68 MHz | 512K, 2 MB | 480 x 160, black and grey | 2 |
| Series 3s (`3s`) | 1994 | V30, 3.84 MHz | 256K | 240 x 80 | 2 |
| Acorn Pocket Book II (`pocketbook2`) | 1994 | V30H in ASIC9 | 1 MB | 480 x 160, black and grey | 2 |
| Workabout (`workabout`) | 1995 | V30H in ASIC9 | 1 MB | 240 x 100, black and grey | 2 |
| Series 3c (`3c`) | 1996 | V30H in ASIC9 | 2 MB | 480 x 160, black and grey | 2 |
| Siena (`siena`) | 1996 | V30H in ASIC9 | 512K | 240 x 160, black and grey | 1, in a box |
| Series 3mx (`3mx`), Workabout mx (`workaboutmx`) | 1998 | V30MX in ASIC9MX, 27.6 MHz | 2 MB | as the 3c's, the Workabout's | 2 |

- **The first chips** (`asic12.*`): ASIC1 has the timers, interrupts, the guard that keeps a program out of the others' memory
  and the display; ASIC2 the keys, the buzzer and the serial bus. The display is memory at 0400, but on the MC at B8000.
- **ASIC9** (`asic9.*`): all of that with the processor in one chip, and the memory in pages of 64K, a clock of seconds, a grey
  plane for the display and digital sound, A-law at 8 kHz.
- **The serial bus** (`serial_bus.*`): everything outside is on it: the disks, the MC's and HC's power supply, the touchpad.
- **The tone dialler** (`devices/sound/pcd3311`): the first Series 3's, which plays a telephone's tones and its alarms.
- **Idle machines are quick to emulate**: they halt until a timer or a key, and the core goes straight to the next beat of the
  timers' clock (512 kHz).

What isn't in MAME, and was found with the ROMs here:

- ASIC1's timer counts four times a second unless bit 2 of the control register is set. The system counts how long it was off
  with it.
- With the display off and that slow timer, the first chips stop their ticks until the timer runs out or ON is pressed. A tick
  would mean to the system that it is on again.
- ASIC1's interrupt register shows what waits even if it is masked, and ASIC9's channel register can be read back.
- Memory that is all zeros looks to an MC or HC like its own; the core's is all ones at power-on.

## Power and memory

**Esc** switches a machine on (**On** on the HCs), and Psion with **1** (or the key **Off**) switches it off.
They go off by themselves after some minutes. Vitrine keeps the whole machine between sessions, one for each model, ROM and choice
of RAM disks. **Power** takes both batteries out, so everything is lost; **Reset** is the button in a hole at the back, which
keeps the memory.

## Solid State Disks

A disk is a file of 64K to 8 MB, a power of two (`.bin`, `.rom`). One that starts with `A5 F1` is a flash disk, which is only
read; any other is RAM, kept as it is written and saved as a file from the Media sheet. The settings put a new RAM disk into drive
A or B: format it from the machine's own Disk menu. The Pocket Book's spelling checker and the MCs' system disks, which came with
them, are firmware and go in by themselves.

What Vitrine types to start a disk in drive A:

| Machines | |
|---|---|
| Series 3 to 3mx, Pocket Books, Siena | Psion+I ("Install"), the drive, Enter; then Enter on the program, which is now the first in the list |
| Workabouts, HCs | nothing: they run the disk's own start-up file |
| MCs | Enter twice, for the title and the kind of batteries; the disk's programs are then on the desktop |

## Keys

The letters and signs are the PC's. The Psion key is Left Alt, the diamond Caps Lock, Menu F11 and Help F10; F1 to F8 are the
buttons under the Series 3's display. A sign that a key has on its right is typed with the Psion key. On an MC the
mouse is a finger on the touchpad.

## Firmware

All local only (Psion's copyright): the ids are `psion3.*`, from MAME's sets `psion3`, `psion3s`, `psion3a`, `psion3a2`,
`psion3c`, `psion3mx`, `pocketbk`, `pocketbk2`, `siena`, `psionwa`, `psionwamx`, `psionhc`, `mc200`, `mc400` and `mcword`.
Our own test ROMs are in `tests/roms/psion3`: `asic12.asm` for the first chips and `asic9.asm` for the later one.

## Sources

- MAME's drivers and chips by Nigel Barnes (BSD-3-Clause), ported: `src/mame/psion/`, `src/devices/machine/psion_asic*.cpp`,
  `psion_ssd.cpp`; its PCD3311 by Curt Coder.
- The ROMs' own code, read for what the chips must do.
- [Psion's SIBO C and hardware development kits](https://archive.org/details/psion-sibo-c-sdk) for the serial bus and the disks.
