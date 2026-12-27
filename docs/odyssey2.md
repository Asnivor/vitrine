<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Magnavox Odyssey 2, Philips Videopac and Videopac+ (`odyssey2`)

A console of 1978 with a flat keyboard: an 8048 with 1K of ROM and 64 bytes inside it, 128 bytes more, and an 8244. Philips sold it in
Europe as the Videopac, and in 1983 the Videopac+, with a second picture of 40 by 24 characters behind the first.

| Model | CPU | Dots | |
|---|---|---|---|
| `odyssey2` | 5.369 MHz | 7.159 MHz, 60 Hz | Magnavox Odyssey 2 |
| `g7000` | 5.911 MHz | 7.094 MHz, 50 Hz | Philips Videopac G7000, also C52 outside France, and under Radiola's, Schneider's and Siera's names |
| `c52` | 5.937 MHz | 7.125 MHz | the French Videopac C52, with a BIOS of its own |
| `g7400` | 5.911 MHz | 7.094 MHz | Philips Videopac+ G7400 |
| `jo7400` | 5.911 MHz | 7.125 MHz | Brandt Jopac JO7400; its CPU and picture have crystals that don't agree, so Backgammon's board flickers as it did |
| `odyssey3` | 5.369 MHz | 7.159 MHz, 60 Hz | Magnavox Odyssey 3 Command Center, a prototype |

## Port 1 (which chooses everything)

| Line | Low |
|---|---|
| P10, P11 | the cartridge's bank |
| P12 | keyboard and sticks |
| P13 | the 8244 |
| P14 | the RAM at 00-7Fh; from 80h up, what a cartridge or a module has |
| P15 | the EF9341: A0 and A1 say what, A2 the direction, whatever the CPU does |
| P16 | writes, and reads of the 8244 |
| P17 | the bright half of the colours |

Port 2's low three lines choose a row of keys or a stick. The keys come back through an encoder, so of two in a row one is seen. The four
lines are also the 8243's in the Videopac+: its P4 and P5 say which colours of the second picture are bright, P6 and P7 which of the first are
let through.

## Cartridges

| Kind | How it is told |
|---|---|
| 1K to 8K, in banks of 2K by P10 and P11 | the rest |
| 12K or 16K, banks by a latch, with the last one while P10 is high (Helicopter Rescue, Trans American Rally, Neutron Star, Air Battle) | by size |
| 4K, of which the first is data for MOVX (4 in 1 Row, Musician) | by the six jumps with which each program begins |
| banks of 3K (Kill the Attacking Aliens) | by its CRC-32, or by an empty first 1K in each 4K |

A cartridge that knows the Videopac+ has its pin B high, which makes the first picture transparent where the second one is. Nothing in a dump
says so: 45 are known by their CRC-32, and "Videopac+ cartridge" is for others.

## Modules

- **The Voice**: an SP0256B-019 at 3.12 MHz with 16K of words of its own. A write to 80h-FFh with P14 low says the word of the address; D5
  low holds the chip. T0 is high while it can't take another. Sid the Spellbinder has 16K more words in its cartridge, which come from the
  firmware `odyssey2.voice_sid` when that cartridge is in.
- **Chess C7010**: an NSC800 with 8K of ROM and 2K of RAM, which thinks while the console shows the board.
- **Home Computer C7420**: a Z80 with Microsoft's BASIC and 16K, for a Videopac+. On tape a one is eight half waves of some 5 kHz and a
  nought is silence; the receiver here holds for 200 us after an edge. Press Play for `CLOAD`, and Record and Play for `CSAVE`.

## Playing

Most games wait for a number: 1 and 2 are on a gamepad's Start and Back. A is the button. Which of the two sticks a game for one player
listens to is its own affair, so the first gamepad moves both until the second player's stick is touched; "Sticks" can keep them apart.

## Checked

- `[i8244]`, `[ef9340]`, `[odyssey2]`; `tests/roms/odyssey2`, our own BIOS, cartridge, character set and module's program, on five models and
  with both modules.

## Open

- The service test cartridges' two digits aren't shown.
- MAME's list of what two overlapping characters look like is empty too: nobody has measured it.
- The Videopac+'s character set is made from the data sheet; no dump of the chip is known.
- The C7420's tapes were not tried with a real recording.
- The Videopac's black and white (N60) and built-in (N20) relatives are not models.

Sources: MAME's driver, chips and list of cartridges (BSD-3-Clause); BizHawk's O2Hawk (MIT) for the shapes.
