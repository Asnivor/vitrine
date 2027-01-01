<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Zorba

A portable computer for CP/M that Telcon Industries brought out in 1983, and that Modular Micros and Gemini Electronics
sold after it: core id `zorba`. What it shares with the Osborne and the Kaypro is in `src/cores/cpm/`.

## 1. Status

Seen to work with the ROM of Modular Micros's Zorba (2026-12-25): CP/M 2.2 with the BIOS 1.7A starts, `DIR`, `STAT`, a
file written on a disk of ours and read back, the games of the user group's disk 12 (`BULLCOW`, `ZWORM2`), and printing on
the serial printer. It runs at about seven times real speed.

The WordStar disk of MAME's set reads as far as its directory, and the programs on it don't load: the dump has nine of the
ten sectors of every track.

## 2. The machine

A Z80A at 4 MHz, 64K, 4K of ROM, a green 9-inch tube (the first ones had 7 inches) with 80 columns by 25, two drives
of 400K, a keyboard on a cable, two serial ports, a parallel one and an IEEE-488 one.

## 3. The hardware, as emulated

- **Memory:** the ROM lies over &0000 to &3FFF at the start. Reading or writing port 05 takes it away, port 04 brings it
  back. What is written there goes into the RAM below it.
- **The picture:** an 8275 at 1.79 MHz a character, which the Z80's DMA controller feeds from &F700, a byte each 15
  characters. While it moves one the CPU waits. The BIOS sets 80 columns by 25 rows of 11 lines, in 110 by 297:
  54.8 Hz. The attributes are inverse, underline, blinking, bright, and a second half of the character ROM.
- **Interrupts:** a mode of the Z80 with a vector from a PROM (U77) that has no good dump. &80 for the disk controller is
  what the ROM needs, &88 for the modem's port is MAME's; the others get &84, which is a guess.
- **The disks:** a WD1793 whose byte requests are interrupts.
- **The serial ports:** three 8251s, for a modem, a printer and the keyboard, clocked by an 8254 at 8 MHz. Port 26 says
  which of them may interrupt.
- **The keyboard:** its codes are the ones in its own microcontroller's tables, and it sends them at 1200 baud. It
  repeats after 0.75 seconds, 15 times a second. Its program isn't run.
- **The beeper:** about 800 Hz, while a bit of the first PIA is set.

## 4. Controls

The keys by their legends, `Key KP0` and so on for the number pad, `Key New Line`, `Key F1` to `Key F19`, `Reset` and
`Power`. CAPS LOCK and SHIFT LOCK stay on until they are pressed again, and show as lit. The rows on the on-screen keyboard
(shape `zorba`) follow the matrix, and weren't checked with a photograph.

## 5. Settings

| Setting | Kind | What it does |
|---|---|---|
| `printer` | sync | a printer on the serial port (the BIOS's choice until `SETUP` changes it), on the parallel one, or none |
| `phosphor` | cosmetic | green, white or amber |
| `speaker_volume` | cosmetic | the beeper |

To print on the parallel port, set `printer` to parallel and run `SETUP` once: B for port B, P for its protocol, C for
"Centronics parallel", then X, which writes the choice on the disk. CP/M's Ctrl+P then prints there.
With the printer set to serial, what the modem's port sends is printed too: `STAT LST:=UL1:` sends CP/M's printing there.

## 6. Media

Two disk drives, for IMD, Teledisk (TD0), DSK and Extended DSK, HFE and SCP, and for IMG files of the sectors alone
(409,600 bytes: ten sectors of 512 bytes a track, numbered 1 to 10 on one side and 11 to 20 on the other). The ROM waits
for Return with a disk in drive A, and Vitrine types it.

A text file in the "serial" slot is sent to the modem's port as another computer on the cable would send it, at the speed
that the port is set to, with a control-Z at its end. `PIP NEW.TXT=TTY:` keeps it. With `PIP CON:=TTY:` each letter shows
twice, as PIP echoes it.

Drive B is also J to P, for the disks of other makers: Televideo 802, DEC VT-180, Xerox 820 and 820-II, Kaypro II, Osborne
and CP/M-86 on an IBM PC. `COMPAT` has more of them.

A `.com` file gets a disk of its own. Put a system disk in drive A and the program in drive B, then type `B:` and its name.

## 7. Firmware

Local only; the SHA-1s are in [firmware.md](firmware.md#zorba-zorba). MAME's set is `zorba`. Telcon's and Gemini's own ROMs
haven't been dumped.

## 8. References

- MAME `src/mame/telcon/zorba.cpp`, `zorbakbd.cpp` (BSD-3-Clause, Robbbert and Vas Crabb). Notices in
  `THIRD-PARTY-NOTICES.md`.
- The listing of the start-up ROM, which we disassembled.

## 9. Open items

In the issue tracker, under [`core: zorba`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+zorba%22).
Nothing is on the IEEE-488 port.

## 10. Decisions

- The 8275 asks for no data before Start Display. MAME's does after a Reset, and the DMA controller, which the ROM
  starts first, then has the picture a character to the left.
