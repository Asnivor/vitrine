<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# TV Boy (`ctvboy`)

Gakken's Compact Vision TV Boy, sold in Japan from October 1983 for 8,800 yen, the cheapest console of its year. A stick and a button on a grip are part
of the case. The console holds only the picture and 2K of RAM: the processor is in each cartridge, a one-chip computer with the game in it.

## The machine

| Address | What |
|---|---|
| 0000-001F | the processor's ports and timer |
| 0040-00FF | 192 bytes of RAM in the processor |
| 1000-17FF | the console's 2K, which the picture is read from |
| 2000 | written: the 6847's mode. Bit 0 GM1, 1 GM0, 2 INT/EXT, 3 A/S, 4 A/G, 5 CSS |
| F000-FFFF | the cartridge's 4K |

The processor is an MC6801U4 (or Hitachi's HD6801V0 in *Shigaisen 200X-nen*) at 0.895 MHz. GM2 of the MC6847 is low, and bit 6 of each byte is its INV.
Its field sync gives an interrupt as the picture's 192 lines end. *Chitaikuu Daisakusen*, *Frogger* and *Robotan Wars* play their sounds by the U4's own second and third output compare.

Port 1: bits 0 and 1 choose a line of the controls, low; bit 5 keeps the sound loud, and when it goes low the sound dies away; bit 6 is the wave;
bit 7 reads the picture's HS. Port 2's bits 1 to 4 read the controls.

## Playing

The arrow keys, Z or Space (A), X or Return (Start, which is B in a game) and P (Pause), or a gamepad's stick, A, B or Start, and Back.

## Open

- How fast the sound dies away is MAME's guess: a hundredth less each millisecond.
- The U4's second input capture and its compares' output pins, which none of the six games uses.
- Inufuto's new games, on a cartridge with an MC6803, 32K of ROM and 8K of RAM, which weren't at hand.
- What the picture shows without a cartridge: here an empty memory, on the console whatever the open bus gives.

## Checked

- `tests/roms/ctvboy`, a cartridge of our own: both memories, the interrupts, HS, the sound, every mode and each control.
- `[ctvboy]`: all six cartridges (local); each has been seen in play.

## Sources

MAME's `src/mame/misc/ctvboy.cpp` (BSD-3-Clause, hap). The [device's README](../src/devices/video/mc6847/README.md) has the MC6847's sources.
