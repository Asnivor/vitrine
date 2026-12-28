<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Atari 5200 SuperSystem (`atari5200`)

Atari's console of 1982 is the 400 computer with other wiring: the same 6502C, ANTIC, GTIA and POKEY, 16K of memory, 2K of ROM, no PIA
and no keyboard but the controllers' keypads. It is a core of its own (open question 12's second answer) on the parts of the Atari 8-bit
core. It was only sold for NTSC televisions.

| Model | Sockets | ROM |
|---|---|---|
| `a5200` of 1982 | 4 | `atari5200.os` |
| `a5200a` of 1983 | 2 | `atari5200.os_a`, with which *K-Razy Shoot-Out*, *Mountain King* and *Pitfall!* don't start |

Either plays with the other's ROM, and with AltirraOS, which comes with Vitrine.

## Map

| Address | What |
|---|---|
| 0000-3FFF | RAM |
| 4000-BFFF | cartridge |
| C000-CFFF | GTIA |
| D400-D4FF | ANTIC |
| E800-EFFF | POKEY |
| F000-FFFF | the ROM, twice |

CONSOL has no keys and no loudspeaker. What is written there goes to the controllers: bits 0 and 1 choose whose keypad and upper
button POKEY sees (the later model has bit 0 only), and bit 2 lets current into the sticks. Without it every stick counts to 228.

A keypad is a quarter of the computers' keyboard, as two of the scan's six lines aren't connected. A key is therefore down at four places
of the scan. With POKEY's debouncing on, no key would ever come through, and the ROM leaves it off: the interrupt comes twice in each scan
while a key is held. The upper button is Shift, Control and Break at once.

## Cartridges

`.a52`, `.bin`, `.rom`, and `.car` with its number for the board.

| Size | Board |
|---|---|
| 4K, 8K, 16K in one chip | from 8000, over and over |
| 16K in two chips | each half twice |
| 32K | straight |
| 40K | *Bounty Bob Strikes Back*: 4FF6-4FF9 and 5FF6-5FF9 choose two windows of 4K |
| 64K to 512K | banks of 32K, by reads of BFC0-BFFF |

A file of 16K without a header doesn't say how many chips it was. Where the program starts tells: below 8000 there have to be two, and from
8000 up the first instruction is only there with the right number. That is right for all 61 cartridges of 16K at hand (compared with MAME's list).

## Playing

The stick is the arrow keys or a gamepad's, Space or A the lower button, Left Ctrl or B the upper one. Return is Start, P Pause,
Backspace Reset, and the digits are the keypad with - for * and = for #; on a gamepad Start, Back, LT, LB and RB. Digital keys push the stick
all the way, which is what most games expect.

*Trak-Ball* as the first controller follows the mouse. The real one makes a stick's voltage out of how fast the ball rolls, and so does this
one, with the arrow keys as well.

## Open

- How far a stick goes: 4 to 224 of POKEY's counts here, with 114 in the middle. Real sticks differ from each other, and games measure them.
- The Trak-Ball's scale, 3 counts for each of the mouse's in a frame, is a guess.
- What the bus has where nothing answers is its last byte.
- The adapter for Atari 2600 cartridges is a 2600: the `atari2600` core.
- The later model's audio input at the cartridge isn't there.

## Checked

- `[atari5200]`; `tests/roms/atari5200`, a ROM and a cartridge of our own.
- All 101 cartridges at hand (local) show their titles, and after Start and the button the most of them are in play. A few that ask for
  another key (*Stargate*, *Astro Chase*, the diagnostics) weren't taken further.

## Sources

MAME's `src/mame/atari/atari400.cpp` (GPL-2.0-or-later) and `src/devices/bus/a800/cart/` (BSD-3-Clause); `DOC/cart.txt` of the atari800
emulator for the CAR numbers; for the chips see `atari800.md`.
