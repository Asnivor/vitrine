<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Game Boy and Game Boy Color (`gameboy`)

Nintendo's handheld of 1989, the Game Boy Pocket of 1996, the Game Boy Light of 1998 with a lit panel, sold in Japan alone, and the Game Boy Color of
1998. One chip has nearly everything in it: see [its README](../src/devices/soc/game_boy/README.md).

## Models

| Model | Chip | Boot ROM | Panel |
|---|---|---|---|
| Game Boy (`dmg`) | DMG-CPU B | `dmg_boot.bin` | green, slow |
| Game Boy Pocket (`pocket`) | CPU MGB | `mgb_boot.bin` | grey |
| Game Boy Light (`light`) | CPU MGB | `mgb_boot.bin` | lit, blue-green |
| Game Boy Color (`color`) | CPU CGB E | `cgb_boot.bin` | 32768 colours |

The boot ROMs aren't needed (`docs/firmware.md`). Without one, or with "Start-up" off, the cartridge starts at once in the state in which the boot
ROM would leave the console. With the Color's, holding a direction and A or B under the logo chooses other colours for an old game, as on the
console.

The picture is 160 by 144 dots, 59.73 times a second. A frame here is always 70224 periods of the clock; when a game turns the panel off and on, its
pictures start elsewhere in the frame, and the last whole one is shown.

## Cartridges

| Board | |
|---|---|
| none | 32K, some with RAM |
| MBC1 | up to 2M; also wired for collections of games |
| MBC2 | with 512 half bytes of RAM |
| MBC3, MBC30 | with a clock |
| MBC5 | up to 8M, some with a motor (not felt) |
| MBC7 | a sensor of tilt and a serial memory |
| MMM01 | collections |
| HuC1, HuC3 | Hudson's, the second with a clock; no infrared |
| Pocket Camera | sees a drawn scene |
| Wisdom Tree's | 32K banks |

What a battery keeps is saved by cartridge. A cartridge's clock runs with the console, not with the calendar: a recording has to play the
same again.

## Playing

The arrow keys, X for A, Z for B, Return for START, Backspace for SELECT; or a gamepad. For Kirby Tilt 'n' Tumble and Command Master: J, L, I and K, or the
right stick, turn the console. Both sides of the cross at once count as neither.

**Settings:** the slow panel (games that flicker to look transparent need it), the Color's colours as on its panel, the volume.
The first Game Boy, the Pocket and the Light can have the colours that the Color gives older games (`palette`): by the game's title, or one of the
twelve sets that the Color offers under its logo. The background and both palettes of objects each have their own four.

## Open

- The link cable, the printer, infrared.
- MBC6 (Net de Get), TPP1, TAMA5 (Tamagotchi 3) and the odd boards of unlicensed cartridges.
- The Super Game Boy is a cartridge of the [Super Nintendo](snes.md), with this core's chip in it.
- The motor isn't passed on to a gamepad.

## Checked

- `tests/roms/gameboy`, a ROM of our own: memories, banks, interrupts, the voices, the objects and the window; on the Color the banks, the speed and
  the transfer.
- `[gameboy]`: mooneye's acceptance and cartridge tests, SameSuite, dmg-acid2 and cgb-acid2 (all MIT, local), and cartridges of each board (local).

## Sources

SameBoy (MIT, Lior Halphon); Pan Docs for the map.
