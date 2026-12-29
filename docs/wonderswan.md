<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# WonderSwan (`wonderswan`)

Bandai's handhelds of 1999 to 2002, designed by Gunpei Yokoi's company Koto and sold in Japan. They can be held level or upright, and have two
sets of four keys for that.

| Model | Year | Chip | Screen | Memory |
|---|---|---|---|---|
| WonderSwan | 1999 | ASWAN | 8 of 16 greys | 16K |
| WonderSwan Color (the default) | 2000 | SPHINX | 241 of 4096 colours | 64K |
| SwanCrystal | 2002 | SPHINX2 | the same on a quicker panel (TFT) | 64K |

The two later ones play the first one's cartridges. The first doesn't play those for the Color only. A `.ws` file from the shelf starts on the
first model, a `.wsc` on the Color.

## The machine

| Address | What |
|---|---|
| 00000 | the chip's RAM |
| 10000 | a bank of the cartridge's RAM |
| 20000, 30000 | two banks of its ROM |
| 40000 | the rest of its ROM; the header is in the last 16 bytes, where the processor starts |

The chip is one: a [V30MZ](../src/devices/cpu/v30mz/README.md) at 3.072 MHz with [everything round it](../src/devices/soc/aswan/README.md). A
picture is 159 lines of 256 clocks, 75.47 a second, or as many lines as a game says.

**Cartridges** (`cartridge.h`) have up to 16M of ROM behind Bandai's 2001 or 2003, and a RAM of up to 512K or an EEPROM of 128 bytes to 2K, which are
kept. The 2003's also have a [clock](../src/devices/rtc/s3511/README.md) in some games. It starts at the time in the settings and goes with the
emulated machine. The KARNAK's timer and samples are there, and the WonderWitch's [flash](../src/devices/nvram/mbm29dl400/README.md), whose whole
content is kept.

**The console's EEPROM** has the owner's name, birthday and more, and the loudness on the later ones. It is kept for each model by itself. A new one has
what the maker put there.

**The start-up.** With the console's own ROM (`docs/firmware.md`) the machine shows its maker's name first; without it the cartridge starts at once.

**The panel.** The first two have a slow one, and some games rely on it: they show something in every other picture. "Slow LCD" and "Panel's colours" are
settings. The colours are mixed as Mesen has them.

## Playing

| On the console | PC | Gamepad |
|---|---|---|
| The four keys under the left thumb (X1 to X4 held level) | the arrow keys | the cross, the left stick |
| The other four (Y1 to Y4 held level) | I, L, K, J | the right stick; Y, RB, X, LB |
| A, B | X, Z | B, A |
| Start | Return | Start |
| Sound | Backspace | Back |

Upright, the picture turns, and the two sets change places with it: the arrow keys are then those below the screen (Y1 to Y4), each with the way that it
has for the player. The console's program says how it is held, by the sign that it lights on the screen. "Held" in the settings fixes it one way.

"Headphones" is on: stereo, and the Color's better samples. Without them the small speaker plays, and Sound changes how loud it is.

## Open

- The screen's own signs (the battery, the speaker, how the console is held) aren't drawn.
- The SwanCrystal starts with the Color's program; its own isn't at hand.
- The cable to a second console, and what plugs in there: the WonderBorg, the WonderWave.
- Benesse's Pocket Challenge V2, which is a WonderSwan with other keys.
- The chips' own open points are in their READMEs.

## Checked

- `tests/roms/wonderswan`, a cartridge of our own, on all three models: the processor's sums, strings and interrupts, the lines' timer, the cartridge's
  EEPROM and clock, the DMA, two layers with a window, sprites, the four voices, each key.
- `[v30mz]`, `[aswan]`, `[s3511]`, `[mbm29dl400]`, `[wonderswan]`.

## Sources

- Mesen2's `Core/WS` (GPL-3.0) and ares' `ares/ws` (ISC): see `THIRD-PARTY-NOTICES.md`.
- ws-test-suite by asiekierka (MIT), whose sources say what the chip was seen to do.
