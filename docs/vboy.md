<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Virtual Boy (`vboy`)

Nintendo's console of 21 July 1995, which stands on a table and is looked into: a picture of red dots for each eye. It was sold for less than a
year, with 22 cartridges.

## The machine

| Address | What |
|---|---|
| 00000000 | the picture processor (VIP): 256K of memory, its registers from 5F800 |
| 01000000 | the sound (VSU), which can only be written |
| 02000000 | the plug for a cable (00-0C), the pad (10, 14, 28), the timer (18-20), the waits (24): a byte at every fourth address |
| 04000000 | a cartridge's own chips; no cartridge that was sold has any |
| 05000000 | 64K of RAM |
| 06000000 | a cartridge's RAM; 8K with a battery in those that were sold, 64K here |
| 07000000 | its ROM, repeated to fill the 16M |
| 08000000 and on | the same again |

The processor is an NVC at 20 MHz: a [V810](../src/devices/cpu/v810/README.md) with ten more instructions. The interrupts, from the lowest: timer,
cartridge, cable, picture. A frame is 400,000 clocks, fifty a second. The [picture processor](../src/devices/video/vboy_vip/README.md) and the
[sound](../src/devices/sound/vboy_vsu/README.md) have their own pages.

**A frame here** is one of the mirrors, which is one of the picture's too. A program that asks for it draws at every second one or fewer.

**Brightness.** A dot's light goes with the time that its LED is on, and a screen's light about with the square of its numbers, so a dot's number
is the root of its light. This is worked out in whole numbers: a film is the same on every computer.

## Playing

| On the pad | PC | Gamepad |
|---|---|---|
| Left cross | the arrow keys | the cross, the left stick |
| Right cross | I, K, J, L | the right stick |
| A, B | X, Z | B; A or X |
| L, R (behind) | A, S | LB or LT, RB or RT |
| Select, Start | Backspace, Return | Back, Start |

**Settings:** what the screen shows (the left eye, the right one, both side by side, both for coloured glasses), red or grey, the volume.

Cartridges are `.vb` files, with a power of two bytes. A cartridge's RAM is kept for its battery.

## Open

- How long the picture's drawing takes with many or leaning worlds: see its README.
- The cable to a second console. A byte that is sent goes out in its time, and ones come back.
- The pad's bit for a flat battery is never set.

## Checked

- `tests/roms/vboy`, a cartridge of our own: both RAMs, the sums, floating point, strings of bits, the exceptions, the timer against the mirrors, all
  four kinds of world, three voices, each button.
- `[v810]`, `[vboy_vip]`, `[vboy_vsu]`, `[vboy]`.

## Sources

- "Virtual Boy: Sacred Tech Scroll" by Guy Perfect, edition of 21 May 2026: most of what the chips do was measured there.
- MAME's V810 (BSD-3-Clause) and Mednafen's `vip.c` (GPL-2.0-or-later): see `THIRD-PARTY-NOTICES.md`.
