# NABU Personal Computer

Core id `nabu`: the home computer that NABU of Ottawa sold from 1982 as the end of a network: a cable TV company sent its
games, lessons and news round and round (a "cycle"), and an adapter picked out what the computer asked for. Here the
adapter has its programs from a file. No network is used.

## 1. Status

Built. Programs of the network, CP/M from the floppy unit and from a hard disk run (2026-12-28).

## 2. The machine

One model, `nabu`: a Z80A at 3.58 MHz, 64K of RAM, 16K for the picture, 4K of ROM (8K in the last ones), and a keyboard
with a processor of its own. The floppy unit's card is always in the first of the four option slots; the hard
disk's is in the second while a disk is in it.

## 3. The hardware as emulated

- **Memory.** The ROM reads at &0000 until bit 0 of port &00 is 1; what is written goes to the RAM below it.
- **Picture.** A TMS9918A at the dots' own timing, 262 lines, 59.92 Hz.
- **Sound.** An AY-3-8910 at 1.79 MHz, in mono. Its port A is the mask of the interrupts and its port B their state.
- **Interrupts.** A priority encoder: the adapter's receiver, its transmitter, the keyboard, the picture, then the four
  slots. The number makes the vector of the Z80's mode 2.
- **Keyboard.** Its 6803 runs its own ROM, scans the keys, the joysticks and the paddles' ADC0809, and sends characters
  at 6992 baud to an 8251. `Caps` is a key that stays down, so it lights.
- **Network.** A 6402 at 111.9 kbaud, and the adapter: its start, status, channel and packet commands. Program 7FFFFF is
  the time, which is that of 24 December 1984 from midnight at power-on, so that a session repeats itself.
- **Floppy unit.** A WD2797 with two drives: 40 tracks with one side or two, or 80 (3.5 inch), five sectors of 1K.
  CP/M learns which from bytes that the format leaves before track 0's first sector; an image doesn't have them, so they
  are made from its size.
- **Hard disk.** A WD1000, whose eight registers are at &D0 to &D7; &DF reads &E8, by which the ROMs find the card in any
  slot. The controller is the shared `devices/storage/hard_disk/wd1002`, with sectors numbered from 0. NABU's disk of 10 MB
  has 306 cylinders, 4 heads and 17 sectors.
- **Printer.** Its port and strobe; never busy.
- **Lamps, and the switch between the television's picture and the computer's**: not shown.

## 4. Firmware

All local only: no permission to redistribute has been found. See [firmware.md](firmware.md).

## 5. Controls

"Key ..." buttons in the keyboard's own rows. `Key Sym` is Alt, `Key Yes` Home, `Key No` Insert, `Key Pause` End, `Key TV
NABU` Page Up, and `Key Page Back` and `Key Page On` (the keys with bars) the keypad's 7 and 9. `P1` and `P2` are the
joysticks, `Paddle 1` to `Paddle 4` the paddles. Then `Reset` and `Power`.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `model` | sync | `nabu` | |
| `rom` | sync | `auto` | The first ROM, which starts from the network at once, or version 14 when drive A has a disk, or there is a hard disk, at power-on or reset. `reva`, `ver14`, `ver17`, `revb` and `ver29` choose one |
| `volume` | cosmetic | 75 | |
| `palette` | cosmetic | `datasheet` | or `memu`, `monochrome` |

## 7. Media

| Slot | Files |
|---|---|
| Network cycle | `.nabu`: one program; `.pak`: one in its packets; `.npz`: a zip archive of several, named by their numbers (`000001.nabu` is the first the machine asks for) |
| Drives A and B | `.img`, `.dsk` of 200, 400 or 800 KB; `.td0`, `.imd`, `.hfe` |
| Hard disk | `.chd`; `.hdd`: a plain image of its 512-byte sectors |

- **A program**: put it in before the machine is on, or press `Reset` after. It starts by itself.
- **A disk**: put it in drive A before the machine is on, or press `Reset` after; at the menu press `2`, and `GO`.
- **A hard disk**: the same, with `3`.

## 8. Checked with

Snake, Frogger and a packet file from the network; CP/M 2.2 and 3 from disks; two hard disk images from nabunetwork.com
(`hdd_boot.zip`, and `hdd_leo2_mbasic.zip` with MBASIC), which the ROM starts.

**The network of the time** (2026-12-29): the two preserved cycles, with 345 and 347 files each. The start-up program, "BOOTP
VERSION 3.01", runs, then the network's menus with about 150 programs, and from them *Antarctic Venture*, *Aquattack*,
*Circus Charlie* and *Flip and Flop*. *Pac-Man* (000105) is damaged in both cycles, in its fifth and sixth packets.

A cycle's file can have filler behind its last packet, and one lacks its last byte; both are taken. Of a damaged file the
packets before the damage are kept.

## 9. Not done

- **The serial card**, and the 80-column card that some CP/M disks want.
- **Later adapters' commands** (RetroNET's files and streams).

## 10. References

- The machine's own ROMs.
- `coldboot.asm` and `ldrbios.asm` in `hdd_boot.zip` (Brian Johnson, 2022): how a program finds and reads the hard disk.
- MAME `src/mame/misc/nabupc.cpp`, `nabupc_kbd.cpp`, `src/devices/bus/nabupc/*`, `src/lib/formats/nabupc_dsk.cpp`
  (BSD-3-Clause, Brian Johnson).
- nabud `libnabud/nabu_proto.h` and its adapter (BSD, Jason Thorpe): the commands and the packets.
