<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Xerox 820

Xerox's office computers for CP/M, and the Ferguson Big Board, the kit whose design Xerox bought for them: core id
`xerox820`. What they share with the Osborne and the Kaypro is in `src/cores/cpm/`.

## 1. Status

Seen to work with local ROMs and disks (2026-12-25): the Xerox 820, the 820-II and the Big Board start CP/M 2.2 from their own system
disks. Of Dunfield's Big Board disks, `BB1.IMD` works; `BBCPM.IMD` has lost its header and isn't recognised.

## 2. The machines

| Model | Year | What it is |
|---|---|---|
| Xerox 820 (`820`) | 1981 | A Z80 at 2.5 MHz, 64K, 80 columns by 24, an FD1771 (single density). Monitor 2.0 |
| Xerox 820-II (`820ii`) | 1982 | 4 MHz, an FD1797 (double density), characters that are inverse, dim, blinking or graphics, a speaker. Monitor 4.01 |
| Big Board (`bigboard`) | 1980 | The 820's board before Xerox: the same but for the monitor, the way that it chooses a drive, and a beeper |

Left out:

- **The 16/8** (1983): the 820-II with a position-encoded keyboard and an 8086 on a second board. As a Z80 machine it
  runs what the 820-II runs. It needs the monitor 5.0, the other keyboard and the 8086 board, and is a job of its own.
- **The 820-II with a hard disk**: the SASI board in place of the FD1797's.
- **The Big Board II**: another design, with an SIO for the keyboard and a DMA chip.
- Other makers' monitors for the 820 (SmartROM, Plus2).

## 3. The hardware, as emulated

- **Memory:** 64K of RAM. Bit 7 of the system port puts the ROM at &0000 and the screen's memory at &3000 in place of
  the RAM below &4000, or below &C000 on the 820-II, where the rest reads &FF.
- **The picture:** 80 by 24 characters of 7 dots by 10 lines, 700 dots by 260 lines at 10.69425 MHz: 58.8 Hz. Port 14h
  takes the row at the bottom from the address bus. A character with bit 7 blinks.
- **The 820-II's marked characters:** the last of ports 34h, 35h and 36h that was written, with bit 6 of the system
  port, says what bit 7 of a character means. This was worked out from the monitor's escape codes (`ESC 4`, `5`, `7` and
  `8`: graphics, blinking, inverse and dim) and from what is in the two character ROMs; MAME doesn't have it.
  How the two lines below a character's eight look is a guess: lit in inverse, and the last line again in graphics.
- **The disks:** the CPU moves each byte itself and waits for it with HALT; while it is halted, the controller's
  requests are NMIs. A drive is of the size of the disk in it, 5.25 or 8 inches. An empty drive is a 5.25-inch one, and
  on the Big Board an 8-inch one.
- **The keyboard:** an 8748 that runs its real ROM. The 820-II's says that it is there half a second after power-on.
- **Interrupts:** the SIO, the system PIO, the general PIO and the CTC, in that order.
- **The Big Board's beeper** sounds for 40 ms at a pitch of our choosing (950 Hz): the board has the pulse only.

## 4. Controls

The keys by their legends, `Key Pad 0` and so on for the number pad, `Reset` and `Power`. LOCK stays down until it is
pressed again, and shows as lit. The places of the keys on the on-screen keyboard (shape `xerox820`) follow the
matrix, and weren't checked with a photograph. The Big Board's keyboard was the buyer's own; it has a terminal's.

## 5. Settings

| Setting | Kind | What it does |
|---|---|---|
| `model` | sync | see §2 |
| `printer` | sync | a printer on the second serial port |
| `phosphor` | cosmetic | green, white or amber |
| `speaker_volume` | cosmetic | the beeper of the Big Board and the 820-II |

## 6. Media

Two disk drives, for IMD, Teledisk (TD0), DSK and Extended DSK, HFE and SCP, and for IMG files of the sectors alone:
92,160 bytes for the 820's 5.25-inch disk, 256,256 for an 8-inch one. The monitor waits for a command:

| Model | Type |
|---|---|
| Xerox 820 | `A`, Return |
| Xerox 820-II | `L`, Return |
| Big Board | Return, then `B`, Return |

A `.com` file gets a disk of its own. Put a system disk in drive A and the program in drive B, then type `B:` and its
name.

## 7. Firmware

Local only; the SHA-1s are in [firmware.md](firmware.md#xerox-820-xerox820). MAME's sets are `x820`, `x820ii`,
`bigboard` and `x820kb`.

## 8. References

- MAME `src/mame/xerox/xerox820.cpp`, `xerox820.h`, `x820kb.cpp`, `x820kb.h` (BSD-3-Clause, Curt Coder). Notices in
  `THIRD-PARTY-NOTICES.md`.
- The listing of the Big Board's PFM monitor, on the disks that came with it.

## 9. Open items

- The 820-II's marked characters against a photograph of a real one.
- The first serial port has no cable: nothing is sent or received.
- The general parallel port has nothing on it.
- A drawn monitor: the picture is shown on the black-and-white set until there is one.
- Test ROMs of our own.

## 10. Decisions

- The monitor 4.01 for the 820-II: the later ones read the 16/8's keyboard.
