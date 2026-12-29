<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# North Star Advantage

Core id `advantage`: North Star's desktop computer of 1981, with a Z80, a green screen that programs draw dot by dot, a
keyboard with fifteen function keys and two disk drives in one case.

## 1. Status

Written 2026-12-29 from North Star's Technical Manual (00464B) and a disassembly of its boot PROM, for facts only; MAME has
no working driver. Tried with both PROMs and the fifteen disks of MAME's `advantage` list. The eleven that have a system
start: CP/M 2.2, North Star's graphics DOS and BASIC, and the demonstration and diagnostic disk. The four others hold data.

North Star's own diagnostics pass: the keyboard in lower case, shift, control, both together, command, and with either
lock; the disks, written and read on both sides; the memory; the picture. The tests in `src/cores/advantage/tests/` run the
keyboard's and the disks' every time. `tests/roms/advantage` is our own test ROM.

- **Memory:** 64K, and 20K for the picture.
- **Media:** two 5.25-inch drives with hard-sectored disks (`.nsi`): 35 tracks, ten sectors of 512 bytes, one side or two.
- **Settings:** the boot PROM (revision B or A), the mains frequency (the picture keeps step with it), and the screen's colour.

Open: the slots are empty (North Star sold serial and parallel boards, a floating-point board, a hard disk and an 8088
board); the second processor's program was never dumped, so `aux_processor.cpp` does what the manual says that it does; no
photograph with a free licence was found (Commons, 2026-12-29).

## 2. Loading

Put a system disk in the first drive. After its tests (ten seconds) the machine asks `LOAD SYSTEM`, and `Return` starts the
disk. Vitrine presses it for you when the disk has a system.

| Disk | What to do |
|---|---|
| CP/M (Turbo Pascal, WordStar, Small-C, FORTRAN-80 and others) | type `DIR`, then a program's name |
| Graphics DOS | it starts BASIC, or type `GO` and a program's name after the `#` |
| The demonstration | choose with a number |
| A disk without a system (dBASE II, some of the user group's) | start CP/M, put it in the second drive, and type `B:` |

`Cmnd`, both `Shift` keys and `Delete` together restart the machine, as the button does.

## 3. The hardware

- Z80A at 4 MHz. A picture has 260 lines of 256 cycles, or 312 with 50 Hz mains; 640 x 240 dots.
- The processor sees four pages of 16K, chosen by ports A0h to A3h: 0 to 3 are RAM, 8 and 9 the picture, 12 to 15 the PROM.
  In the picture, each 256 bytes are one column of 256 lines, eight dots wide. Port 90h has the line that is shown first.
- Port F0h is the control register: the second processor's command, its strobe, the blanking, the speaker and the
  display's interrupt. E0h and D0h are the two status registers.
- The second processor carries out a command within a millisecond and then turns its acknowledge bit over. It gives the
  sector that passes under the heads, the keys (seven wait in its buffer), and starts and stops the motors.
- The disk controller has no sector counter and no address marks: ports 80h to 83h give and take bytes, for which the
  processor waits. Each sector is 33 zeros, FBh, the address byte, 512 bytes and a checksum.

Where the software and the real PROM show something else than the manual:

| Subject | The manual | What they need |
|---|---|---|
| The address byte | the track times 16, and the sector | the cylinder's two low bits in bits 7 and 6, the side in bit 4, the sector |
| Status register 1, bit 3 | set when no interrupt waits | set while the keyboard or the button asks for a reset |
| The parity port's bit | an error's flag | set while checking is on and nothing is wrong, clear while it is off |
| `Cmnd` with the pad's 8 | printed unclearly | BDh |

The sector's number is 15 from the middle of the last sector until the next begins: that is the disk's index hole.

## 4. Firmware

The boot PROM, `advantage.rom_b` (required) or `advantage.rom_a`, 4K each ([`firmware.md`](firmware.md)). Both come from
[nsci-advantageroms](https://github.com/k0x2e/nsci-advantageroms). Revision B first tries by itself to start a disk of
another kind, whose second byte is 76h; none of the known ones is.
