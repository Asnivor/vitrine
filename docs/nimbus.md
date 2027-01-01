# RM Nimbus PC-186

Core id `nimbus`: the computer Research Machines sold to British schools from 1985. It runs MS-DOS on an 80186, but it
isn't an IBM PC: picture, keyboard, disks and sound are its own, and a PC's programs need RM's emulator (`SETPC`).

## 1. Status

Works: MS-DOS 3.10, RM's own programs and IBM ones under `SETPC`, sound, printing, and a hard disk, which starts the machine too. About six
times real time. The network is open.

## 2. The machine

One model, `pc-186`. The later Nimbuses (PC-286, AX) are PC compatibles and aren't here.

| `bios` | Date | |
|---|---|---|
| `1.25a`, `1.31a` | December 1985, June 1986 | No SCSI hard disk |
| `1.32c`, `1.32d`, `1.32f` | March 1987, January and November 1989 | 1.32f is the default |
| `1.40d` | February 1990 | |

## 3. The hardware as emulated

- **Processor.** 80186 at 8 MHz with its own interrupt controller, timers, DMA and chip selects.
- **Memory.** Three banks of RAM, on the board and on the expansion card, which port 80h puts in their places. 128K to
  1.5 MB; what doesn't fit under the ROM is reached by changing the map.
- **Picture.** A gate array with 64K that the CPU can't see. The CPU moves an X and a Y counter by writing to ports 00h to
  1Eh, and the array makes one to sixteen pixels of each word. 320 by 250 in sixteen colours, or 640 by 250 in four, each
  chosen from sixteen. 312 lines of 512 clocks, 50.08 Hz, with the border a monitor shows: 832 dots of 16 MHz.
- **Sound.** An AY-3-8910 at 2 MHz. Its port A feeds an Oki MSM5205, which plays speech and samples.
- **Peripheral controller.** An Intel 8031 with its own ROM looks after the settings memory (an EEPROM) and the
  network. It runs its real program.
- **Keyboard** on a serial line at the Z80 SIO, with the PC XT's key numbers. **Mouse** through the AY's port, each step an
  interrupt.
- **Printing.** MS-DOS's `PRN` is a serial printer at 9,600 baud, on the SIO's channel A, whose receiver is the keyboard's; the parallel port on the 6522 prints as
  well. Whatever is sent to either is kept. Nothing answers on the serial port.
- **Interrupts.** All sources but the SIO share INT0, and each has its own vector. Those not yet taken are kept apart.
- **Disks.** A WD2793 with two 3.5-inch drives of 720K. A SCSI bus with one hard disk.

## 4. Firmware

All local only: no permission to redistribute has been found. See [firmware.md](firmware.md). Needed: the two halves of
BIOS 1.32f and the 8031's ROM. The settings memory as delivered is optional; without it the BIOS makes its own.

## 5. Controls

"Key ..." buttons carry the keyboard's legends. F1 to F12 on the host are Vitrine's hotkeys too (Keys in the menu bar says who gets them), so the Nimbus's F1 to F10 have
left Alt with 1 to 0. `P1 Mouse ...` is the mouse; `P1` and `P2` with a direction or `Fire` are the joysticks.

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `bios` | sync | `1.32f` | |
| `memory` | sync | 1024 | 128K to 1536K |
| `volume`, `voice_volume` | cosmetic | 75, 75 | The AY; the voice chip |

What the settings program stores in the machine's settings memory is kept with the other saves.

## 7. Media

| Slot | Files | |
|---|---|---|
| Drive A, B | `.img`, `.dsk`, `.flp`, `.imd`, `.td0`, `.hfe`, `.scp`, `.mfm` and the other PC disk formats | 720K; TOSEC's `.flp` has a header of 13 bytes, and is written back without it |
| Hard disk | `.hdd`, `.img`, `.chd` and others | SCSI, with BIOS 1.32 or later |

A disk with a system starts by itself. There is no BASIC in ROM: without a disk the machine asks for one.

**A new hard disk** is an empty file of 21,361,152 bytes (41,721 blocks), Seagate's ST225N: `HDFORM` takes only the exact
sizes of the drives it knows. The programs are on RM's "Winchester format tools" disk, and all of the steps are needed:

1. `HDFORM`, type B, drive 0. Its test of the whole disk takes about ten minutes, to "PASSED". Then a reset.
2. `HARDDISK`: F2 for drive C, F2, F4 to create a partition of the largest size, F2, F8 to make it bootable. Then a reset.
3. `FORMAT C:/S`.
4. `STAMP`, then C, writes the code that starts the disk, and restarts the machine. Without it the BIOS stays at "Loading
   operating system", as it jumps into an empty block.

## 8. Checked with

| Software | Seen |
|---|---|
| MS-DOS 3.10 (releases 2.06C and 3.02A) | Starts, asks for the date and time, `DIR` |
| Welcome disks 2.00B and 3.00C | The menus, the help pages, the "3D Nimbus" demonstration's title |
| RM BASIC 1.0F | Calculates; `NOTE` is heard |
| `SETPC /C`, then Topologika's Acheton from drive B | Plays |
| `HDFORM` 1.02B, `HARDDISK` 1.1J, `FORMAT` 2.0A and `STAMP` 2.1a on a new hard disk | Each to its end: "PASSED", one partition, the system transferred |
| That hard disk without a floppy, BIOS 1.32f | MS-DOS 3.10 starts to `C>`; `DIR`; `HARDDISK`, copied to it, runs from it |

Topologika's games are for the IBM PC. Started without `SETPC`, as their disks do, they wait for a key behind a blank picture.
The BBC BASIC 1.10a disk says "Incorrect computer system"; why isn't known.

Our own test ROM (`tests/roms/nimbus`) tests every bank of RAM in both maps, the video memory, each mode and update,
the timers, DMA, the 8031's mailbox, the sound and the voice chip, and every key.

## 9. Open items

In the issue tracker, under [`core: nimbus`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+nimbus%22).

## 10. References

- MAME `src/mame/rm/rmnimbus.cpp` and its other files (BSD-3-Clause): the ports, the gate array, the maps and the 8031's
  wiring. Ported; see [THIRD-PARTY-NOTICES.md](../THIRD-PARTY-NOTICES.md).
- The BIOSes themselves, disassembled, for the timer's count of a frame, the order of the interrupts and the disk's commands.
