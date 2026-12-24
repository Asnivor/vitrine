# UKNC

Core id `uknc`: the Elektronika MS 0511, the "educational computer of the scientific centre" of 1987. Two PDP-11
processors share its work: the central one runs RT-11 and the programs, the peripheral one the picture, keyboard, disks,
tape and sound.

## 1. Status

Written and run 2026-12-23 (§9 has the software tried):
- **Processors.** Two 1801VM2s with their own address spaces, HALT modes and interrupts, timed from measurements.
- **Picture.** The list of lines in memory, three bit planes, a palette, scale and cursor for any line, 640 x 288, 50.08 Hz.
- **Channels.** The three from the central processor and the two to it, with their interrupts and resets.
- **Disks.** Four drives on the 1801VP1-128, read and written.
- **Keyboard**, speaker, timer, cassette, two cartridge slots.
- **Services.** Memory domains, registers, disassembler, tracer and hooks for either processor, on-screen keyboard, media
  slots, disk information, drive lights.

Not there: the hard disk cartridge, the AY and Covox boards, the mouse, the network and a printer's paper.

## 2. The hardware as emulated

- **Clocks.** The central processor runs at 8 MHz and the peripheral one at 6.25 MHz, both from the gate arrays. A line is
  64 us. A frame is taken as 312 lines.
- **Memory.** Three planes of 64K. The peripheral processor has plane 0 with 32K of ROM over its upper half, which parts of
  register 177054 swap for RAM or a cartridge. The central one has the other two, one byte from each making a word.
- **Planes.** Registers 177010 to 177026 (and 176640 and 176642 on the central side) reach any byte of all three planes, and
  draw eight dots in a pen and paper colour at once.
- **Times.** The peripheral processor takes 20 clocks for each word of RAM, the central one is never held up. How the times
  were found is in the [1801VM2's README](../src/devices/cpu/k1801vm2/README.md).
- **List of lines.** It begins at 000270 in plane 0. Each entry has the address of a line in the planes and the next entry's.
  Two bits say that the next entry is longer, and has a palette, or the scale, the shades and the cursor.
- **Power.** The peripheral processor starts alone. Its ROM lets the central one go by register 177716.
- **Timer.** 177710 to 177714, at 2 to 16 us. Its count's bits are the speaker's tones, and the tape's edges can stop it.
- **Tape.** 177716's bit 0 in and bit 1 out. The machine doesn't control the recorder's motor.

## 3. Starting

The ROM shows a menu. `1` and Enter starts the disk in drive 1, `2` and Enter a cartridge, `5` and Enter a tape (then press
Play); `7` tests the machine. Vitrine's typed loading does the first two. УСТ (Print Screen on the host) opens the machine's
own settings, ИСП leaves them.

RT-11 asks for a date: `01-01-99`, then Enter. FODOS also asks for the time and a file to start with: Enter passes both.
`DIR` lists the disk, and `RU MZ1:NAME` runs a program from drive 2.

## 4. Firmware

One ROM of 32K, local only; see [firmware.md](firmware.md). The common 32,256-byte image works too: the last 512 bytes are
behind the registers.

## 5. Media

| Slot | Files | |
|---|---|---|
| Drives 1 to 4 | `.dsk`, `.img` | 80 tracks of ten 512-byte sectors, one or two sides |
| Tape | `.wav`, `.csw` | |
| Cartridge 1, 2 | `.bin`, `.rom` | 24K |

## 6. Settings

| Setting | Kind | Default | |
|---|---|---|---|
| `monitor` | cosmetic | colour | or monochrome |
| `volume`, `tape_volume` | cosmetic | 50, 0 | |
| `debugger` | cosmetic | central | Which processor the debugger shows, from the next start |

## 7. Assumptions

No source settles these:
- 312 lines in a frame, and the frame interrupt at its start.
- The ROM's bus time, and the times of RTS, RTI, MARK, JSR and the traps.

## 8. Open

- The typist's `+` does nothing in BASIC, as it presses the keypad's key. `{Shift+;}` types one.
- Typed loading doesn't start a tape (§3).
- A tape loads in real time. The ROM's loop that waits for an edge goes round only a few times in a pulse, so taking its
  passes out, as other cores do, would save little.
- The IDE hard disk, the AY, the Covox, the mouse and `.rtd` images.
- The Russian manuals are DjVu scans and were not read.

## 9. Compatibility

- **Disks.** Ten of the twelve images here start: RT-11 and FODOS systems (`GD`, `disk1`, `fodostm1`, `jek`, `rt11a5`,
  `sys1002wdx`, `turbo`), the book "Стань стальной крысой" (`steel_rat`), and the game menus of ИТО (`ito90`, `ito91`). The
  other two aren't system disks, and the machine says so: `game` lacks a monitor file and `various` has no boot block.
- **Tracks.** An image's tracks are made without an index mark, as the UKNC's ROM formats them. With one, the ROM never finds
  sector 1.
- **Games.** From `game` in drive 2, Goblin, Digger, Castle, Soucob, Land, Tetris, Saper and Chess come to their title or
  first question. Conan and Puckman start from ИТО's menus.
- **Cartridge.** The Vilnius BASIC (`romctr_basic.bin`) starts and calculates.
- **Tapes.** `UKNC_VERT.wav` (Military Marathon) and `UKNC_ANT.wav` (Boulder Dash) load to their titles from the menu's `5`.
- **Sound.** 3000 frames give 59.904 s, as they should at 50.08 Hz.
- **Not tried.** The IDE cartridge's ROM, writing to a disk or a tape, and drives 3 and 4.

## 10. Sources

UKNCBTL (LGPL-3.0-or-later), from which the core is derived, with its documents and its photographs of test programs on real
machines.
