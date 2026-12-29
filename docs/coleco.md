<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# ColecoVision (`coleco`)

Coleco's console of 1982: a Z80A, Texas Instruments' TMS9928A with 16K of its own, an SN76489A, 8K of ROM and 1K of RAM. Coleco's ADAM
(`adam`) and Bit Corporation's Bit 90 (`bit90`) are the same with a computer round it.

| Model | Television | ROM |
|---|---|---|
| `coleco` ColecoVision | NTSC, TMS9928A | `coleco.bios`, the ADAM's OS 7 as well |
| `coleco_pal` ColecoVision (Europe), sold by CBS | PAL, TMS9929A | `coleco.bios_pal` |
| `splice` Splice Vision (Brazil) | as the American one | `coleco.bios_splice` |
| `onyx` Microdigital's Onyx (Brazil), a prototype | as the American one | `coleco.bios_onyx` |
| `arcade` Telegames' Personal Arcade, Bit Corporation's Chuang Zao Zhe 50 of 1986 | as the American one | `coleco.bios_dina`, 16K |
| `dina` Telegames' Dina | PAL, TMS9929A | the same |

The European ROM differs in 49 bytes. Its games take their time from the picture, and so run a sixth slower.

The Dina and the Personal Arcade have a game, *Meteoric Shower*, in the second half of their ROM. It shows at 8000-9FFF while no cartridge is
in. They have no expansion socket, so no Super Game Module.

## Map

| Address | What |
|---|---|
| 0000-1FFF | ROM |
| 2000-5FFF | the expansion socket |
| 6000-7FFF | the 1K of RAM, eight times over |
| 8000-FFFF | cartridge |

| Port | Written | Read |
|---|---|---|
| 80-9F | the controllers show their keypads | |
| A0-BF | video chip, A0 its MODE | the same |
| C0-DF | the controllers show their sticks | |
| E0-FF | SN76489A, which holds the CPU for 32 cycles | a controller, A1 choosing which |

The CPU has 3.58 MHz, a third of the picture's crystal, and waits a cycle at every opcode fetch. The video chip's interrupt is the NMI.

## Cartridges

`.col`, `.rom` and `.bin`. The board is told from the contents:

| Board | Told by | Pages |
|---|---|---|
| to 32K | its size | none |
| MegaCart, to 1 MB and beyond | AA 55 or 55 AA at the start of the last 16K | the last 16K at 8000; at C000 the 16K that a read of FFC0-FFFF names |
| 31 and 63 games in one | the same at the start of the last 32K, in more than 512K | 32K, named by such a read; the last at the start |
| Activision's | at the start of the file, and a store to FF90 or FFA0 | the first 16K at 8000; at C000 another, by a write to FF90, FFA0 or FFB0 |
| Super Game Cartridge | at the start of the file, otherwise | four of 8K, the last three by writes to FFFC-FFFE |

Activision's board may have an EEPROM: *The Black Onyx* a 24C02, *Boxxle* a 24C256. The Bit 90 takes all of these too.

## Controllers

A setting says what is plugged in. All of it has a keypad, which most games want before they start:

| Setting | What |
|---|---|
| `hand` | the two controllers that came with it |
| `super_action` | two Super Action Controllers: four buttons, and a roller that turns |
| `driving` | the steering wheel (Expansion Module #2) in the first socket, a hand controller in the second |
| `roller` | the Roller Controller's ball in both |

A thing that turns interrupts the CPU at each step. For a moment bit 4 of its port is low, and bit 5 says which way. The routine for it
in ROM (1F88) counts up when bit 5 is low.

## Playing

The first controller is the arrow keys, Space and Left Ctrl, with Z and X for the Super Action Controller's third and fourth buttons;
or a gamepad's stick, A, B, X and Y. The keypad is on the PC's digits, - for * and = for #. On a gamepad Start is 1, RB 2, RT 3, Back * and LB #.

What turns follows the mouse or a gamepad's right stick. The wheel follows Left and Right too, and Space is the pedal. One player then
drives alone: Up, Down, the second button and the keypad go to the second socket's controller, which has the gears.

## Super Game Module

Opcode's module of 2012, on by default as old games don't notice it: an AY-3-8910 at ports 50 to 52, 24K of RAM at 2000-7FFF once bit 0 of
port 53 is set, and 8K in the ROM's place while bit 1 of port 7F is clear. Many new games need it.

## Open

- How long a step's interrupt lasts (11 us here, as in MAME) and how long the lines show it (100 us) nobody has measured.
- What an EEPROM or the Super Game Cartridge's flash memory keeps is lost with the power: only the EEPROM is written at all.
- Expansion Module #1, which plays Atari 2600 cartridges, is a machine by itself: that is the `atari2600` core.
- The Dina and its kin have a second socket, for SG-1000 cartridges, and then work as that console. How the machine changes over isn't
  documented, and MAME doesn't do it either; the `sc3000` core plays them.
- *Super Sketch*, the Kid Vid and the light gun aren't there.
- Splice's ROM isn't at hand, so its own start picture hasn't been seen.

## Checked

- `[coleco]`, `[i2ceeprom]`; `tests/roms/coleco`, our own ROM, in eight cases.
- Real cartridges (local); the Dina's and the Personal Arcade's own game, *Meteoric Shower*; the Onyx's screen.

## Sources

MAME's `src/mame/coleco/coleco.cpp` and `src/devices/bus/coleco/` (BSD-3-Clause), the ROMs themselves, and Atmel's data sheets for the
EEPROMs. The codes of * and # come from the ROM's own table: the ADAM and the Bit 90 had the two the wrong way round until 28 December 2026.
