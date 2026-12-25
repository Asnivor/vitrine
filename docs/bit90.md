<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Bit Corporation Bit 90

Core id `bit90`: a home computer of 1983 from Taiwan, sold in Europe. It is built round a ColecoVision's parts and plays
the ColecoVision's cartridges; without one it starts a BASIC of its own.

## 1. Status

Written 2026-12-25. The tests of the core are in `src/cores/bit90/tests/`, our own ROM in `tests/roms/bit90/`.

- **BASIC** 3.1 (the default) and 3.0. **Memory:** 2K, or with the 16K or 32K card (32K is the default).
- **Media:** ColecoVision cartridges (`.col`, `.rom`, `.bin`, to 32K); cassettes as `.wav` and `.csw`, saving to a tape.
- **Controls:** all 66 keys, RST among them; two ColecoVision controllers with their keypads.
- **Printer:** through its card, with BASIC 3.0's `COPY ON`.

Open:

- The RS-232 card (an 8251 at ports 44h and 45h) and the ColecoVision's other controllers (steering wheel, roller) aren't
  fitted. Bank-switched homebrew cartridges of more than 32K are refused.
- BASIC 3.1 prints only through a later card with a ROM of its own (it looks for AAh and 55h at &7FFA and calls &7800),
  of which no copy is known. Programs that drive the plain card themselves print with either version.
- The cards for more memory that went inside later boards are not told apart from the outside card.
- How a cartridge and the memory card share the bus when a program turns the card on is assumed: the cartridge wins.
- The on-screen keyboard shows the BASIC words but not the 69 graphic characters, which our fonts don't have.

## 2. Use

The start-up picture stays for about 12 seconds before BASIC or a cartridge starts. That is the machine's own doing.

| To do | Type |
|---|---|
| Load a program | `LOAD`, Return, `Y` at `READY?`, Play; then `RUN` |
| Save one | `SAVE "NAME"`, Return, Record, `Y` |
| Load or save machine code | `BLOAD "NAME"`; `BSAVE "NAME",start,length` |
| Type a whole BASIC word | hold BASIC (Left Alt) and press the key under it |
| Type a graphic character | press the key with Bit's mark (Right Alt), then the key; with Shift for the left one |
| Stop a program | ESC (the PC's End key) |

Vitrine types the first of these by itself when a tape is started. The machine's keys play a cartridge too: the number
keys stand for the first controller's keypad.

## 3. The hardware

- **CPU:** Z80A at 3.579545 MHz (the picture's 10.738635 MHz crystal over three), a wait at each opcode fetch.
- **Memory:** ROM at &0000 to &3FFF; the first 8K is U4 (the start-up picture and the ColecoVision's routines) after a
  reset, and U3 (BASIC) once port &88 has been read. 2K of RAM at &6000, four times over. The cartridge from &8000.
- **The memory card** gives RAM from &8000. Writing port &4F turns it on, &4E or a reset off. BASIC turns it on at the
  start, and off again if there is no RAM to be found. (The drawing of the 32K card has the two the right way round;
  notes elsewhere have them exchanged.)
- **Picture:** TMS9929A, 50 Hz, with 16K of its own, at ports &A0 and &A1. Its interrupt is the Z80's NMI.
- **Sound:** SN76489A, written at &E4 to &FF where A2 is high; it holds the CPU for 32 cycles a byte.
- **Keyboard:** the line in bits 4 to 7 of port &E0 (A2 low), its keys read at &C0, low when pressed.
- **Controllers:** writing &80 chooses the keypads and second buttons, &C0 the sticks and first buttons; read at &E0 and
  &E2. No code of a keypad's key is a bit to itself: two keys at once read as another.
- **Tape:** out on bits 0 and 1 of port &E0, which make four levels; in on bit 7 of &E2.
- **Printer card:** data at &48, whose bit 0 reads busy; bit 0 of &4A is the strobe, low when active, and bit 1 the
  printer's reset. BASIC 3.0 leaves out the line feeds.

A bit on the tape is one whole cycle, long or short. BASIC times it with the loop at &1EF0 of U3, which the core cuts short
while a tape plays; what is loaded is the same.

## 4. Compatibility

- The first 82 cartridges of MAME's software list were started: nearly all reach their game or its menu. The machine's own routines differ from the ColecoVision's in places (its owners have
  published patches): Carnival starts again and again, as it does on the real one. The picture stayed blank or was
  damaged with Campaign '84, Mr. Do!'s Castle and one listed as `mking`; the cause isn't known.
- A recording from a real machine, the maker's demonstration program, loads and runs.

## 5. Firmware

Three ROMs of 8K for each version (`bit90.u4`, `bit90.u3`, `bit90.u2`; version 3.0's are `bit90.30_u4` and so on). They
are Bit Corporation's and aren't shipped.

## 6. Sources

Bit Corporation's circuit diagrams and Operation Manual (1984), as kept with technical notes and programs by
[b3rendsh](https://github.com/b3rendsh/bit90); the machine's ROMs; MAME's `src/mame/coleco/coleco.cpp`; a photograph for the
keyboard.
