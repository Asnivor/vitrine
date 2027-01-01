<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Neo Geo Pocket (`ngp`)

SNK's handhelds of 1998 and 1999, with a small joystick that clicks. Most of what was sold for the first one plays on the second, and the other way
round.

| Model | Year | Video chip | Screen |
|---|---|---|---|
| Neo Geo Pocket | October 1998, Japan | K1GE | 8 greys |
| Neo Geo Pocket Color (the default) | March 1999 | K2GE | 146 of 4096 colours; it colours older games in |

## The machine

| Address | What |
|---|---|
| 000000 | the chip's registers; from 80 on what SNK added |
| 004000 | 12K of RAM, kept by a battery |
| 007000 | 4K more, which is the Z80's memory too |
| 008000 | the [video chip](../src/devices/video/k1ge/README.md) with its 16K |
| 200000, 800000 | the cartridge's [flash](../src/devices/nvram/ngp_flash/README.md), of one chip or two |
| FF0000 | the console's own program, 64K |

A [TLCS-900/H](../src/devices/cpu/tlcs900h/README.md) at 6.144 MHz, or slower if a game says so, is in one chip with
[timers and transfers](../src/devices/soc/tmp95c061/README.md) and a Z80 at 3.072 MHz, which plays the [sound](../src/devices/sound/t6w28/README.md).
Two converters of eight bits can take the sound chip's place. A picture is 199 lines of 515 clocks, 59.95 a second.

**The console's own program is needed** (`docs/firmware.md`). Games call it for nearly everything, and it can't be left out.

**Power.** With its batteries in, the console waits for its power button. Vitrine presses that once for you. "Console Power" is the button: a press
turns the console off, or on again.

**The first start.** A console whose memory is empty asks for a language, colours for the older games and the date. "Owner's language" has answered that
beforehand, by putting what the console's program would keep into the memory (6C7A, 6E95, 6F87, a sum at 6C14, and on the colour console 10h at 6F91, by which games know it); "Let the console ask" leaves it empty.

**What is kept.** The 12K and 4K of RAM stay between runs, for each model by itself: the owner's language and the console's settings are in there. Games
save into their cartridge's flash, of which we keep what they have changed.

**The clock** starts at the time in the settings when the machine is switched on, and goes with the emulated machine.

## Playing

| On the console | PC | Gamepad |
|---|---|---|
| Joystick | the arrow keys | the cross, the left stick |
| A, B | Z, X | A, B |
| Option | Return | Start |
| Power | Backspace | Back |

Without a cartridge the console shows its own menu, with a calendar, a horoscope and its settings.

"Start-up picture" off leaves the console's name out at the start. "Battery" sets a full or weak battery. "Panel's colours"
and "Slow LCD" are how the picture looks. The paler colours are our
own mixture and weren't measured.

## Notes

- The registers B4 to B7 only keep what is written to them.
- The devices' own open points are in their READMEs.

## Open items

In the issue tracker, under [`core: ngp`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+ngp%22).

## Checked

- `tests/roms/ngp`, a program of our own in place of the console's, on both models: the processor's sums, blocks and frames, a channel's transfers, the
  timers against the lines, the Z80 with its mailbox and interrupts, a cartridge's flash, the clock, two planes and a chain of sprites, four voices, the
  power button and each key.
- `[tlcs900h]`, `[tmp95c061]`, `[k1ge]`, `[t6w28]`, `[ngp_flash]`, `[ngp]`.

## Sources

- ares' `ares/ngp` and its TLCS-900/H (ISC), and MAME's TLCS-900 (BSD-3-Clause): see `THIRD-PARTY-NOTICES.md`.
- Toshiba's data books for the TLCS-900/H and the TMP95C061.
