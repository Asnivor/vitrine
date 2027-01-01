# Philips :YES

Core id `yes`: Philips Austria's computer (P2056) of April 1985. It came with Digital Research's DOS Plus and runs those
MS-DOS and CP/M-86 programs that keep to the system's calls; its hardware isn't a PC's.

## 1. Status

Works, at about seven times real time: DOS Plus starts from its disk, takes commands and lists its files. No other software for the machine has been found.

## 2. The hardware as emulated

MAME's driver doesn't run, and no technical manual was found. How the parts are wired was read from the BIOS, with John
Elliott's description of the machine.

- **Processor.** 80186 at 8 MHz with its own interrupt controller, timers and DMA. Timer 0 gives the 100 Hz clock; timer 1 holds
  the disk motors on.
- **Memory.** 128K, or 256K and 640K with the Professional Expansion Board. The last 64K hold the picture and the BIOS's variables.
- **Intel 8256** (port 400h): printer, serial port, and the interrupts of the keyboard and the vertical sync. What the
  serial port sends is printed as well.
- **Picture** (ports 500h, 5C0h, 5E0h). An HD6845S and a palette of sixteen entries. Text of 40 or 80 columns with two sets of
  256 characters; 640 by 252 in four colours, 320 by 252 in sixteen, 160 by 252 in sixteen, and 640 by 352 on the monochrome
  monitor.
- **Monitor.** The BIOS reads which of four is connected and gives each its own timing. The CRTC's clock isn't known: 14.31818 MHz
  over sixteen is assumed, since it gives a television exactly its 312 lines at 50 Hz.
- **Keyboard** (port 5A0h). Its processor isn't dumped, so it is emulated by what the BIOS expects: a code for each key that goes
  down, a byte for the shifts and locks, and a repeat of its own (half a second, then twelve a second: estimates).
- **Disks.** A WD2797 (port 480h) with two 3.5-inch drives of 720K, over DMA.
- **Beeper.** One bit of port 5E0h.

## 3. Firmware

All three files are needed: the ROM's two halves and the characters. All local only: no permission to redistribute has been found.
See [firmware.md](firmware.md).

## 4. Controls

"Key ..." buttons carry the British keyboard's legends. F1 to F12 on the host are Vitrine's own, so the :YES's F1 to F10 have left
Alt with 1 to 0; Esc is left Alt with E. "Key Do" (End) goes back to the BIOS's menu. The names of that key and of "Key Undo"
are ours: no photograph shows their legends.

## 5. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `memory` | sync | 640 | 128K, 256K or 640K |
| `monitor` | sync | `colour` | `mono`, `composite`, `scart` |
| `volume` | cosmetic | 50 | |
| `phosphor` | cosmetic | green | Of the monochrome monitor: amber, white |

## 6. Media

Drives A and B take 720K disks as `.img`, `.imd`, `.td0`, `.scp`, `.hfe`, `.mfm` and the other PC disk formats. A disk whose boot
sector names the :YES starts by itself; without one the ROM shows a
picture that asks for a disk.

The DOS Plus master disk begins by making a system disk of itself, and goes on only if it is write-protected.

## 7. Checked with

The ROM without a disk, on each monitor and with 128K and 640K. The DOS Plus master disk: its program for making a system disk
reads the master and asks for the empty one. A copy without that program (`AUTOCONF.EXE`): `A>`, `DIR` of its 62 files, and the
status line's clock.

Our own test ROM (`tests/roms/yes`) tests RAM, the four kinds of picture on three monitors, the timers of both chips,
DMA, the disk controller's registers, the beeper and every key.

## 8. Open items

In the issue tracker, under [`core: yes`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+yes%22).

## 9. References

- John Elliott, https://seasip.info/VintagePC/yes.html: the memory, the ports and the BIOS's variables.
- MAME `src/mame/skeleton/yes.cpp` (BSD-3-Clause): the ports and the ROMs' places.
- Intel, 8256AH data sheet and AP-153.
