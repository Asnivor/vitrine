<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Socrates (`socrates`)

Video Technology's console of 1988 to learn with: spelling, sums, music and drawing are in it, and there were eight cartridges at least. Its
keyboard has no wire, and a pad at either end for two players.

## The models

| Model | What it is | ROM |
|---|---|---|
| `socrates` | America, 60 pictures a second | `27-00817-000-000` |
| `socrates_pal` | the same in Europe, 50 pictures | the same |
| `saitout` | Socrates Saitout, French, sold in Canada | `27-00884-001-000` |
| `weiss` | Yeno's Professor Weiss-Alles, German, 50 pictures | `27-00885-000-000` |

## How it works here

- **Keys:** the letters and digits are themselves; Home is MENU, Page Up ANSWER, Page Down HELP, Backspace ERASE. On a gamepad Start is ENTER and
  Back is MENU.
- **The pads:** the arrows and Right Ctrl, or the first gamepad, for the left one; the keypad, or the second gamepad, for the right one.
- **The mouse** is always there. CAD Professor Maus wants it.

## Open

- **Speech.** The module with Toshiba's TC8802 can't be plugged in: how the chip keeps its speech isn't documented. Its ROMs are dumped.
- **The processor's speed.** The picture takes the RAM from it for part of the time, and nobody has measured which cycles. It runs at nine twentieths
  of its clock, as in MAME.
- **The receiver's chip** was never read out. How soon a held key counts again is a guess.
- The voices' third register makes sounds that nobody has described. It is silent.
- The touch pad, and the Video Painter of 1991 with the same gate array, whose tablet speaks to a chip that isn't dumped.

## Checked

- `tests/roms/socrates`, a ROM of our own: the RAM's banks through both windows, the ROM's and a cartridge's, the interrupt, the beam's bits, both
  voices, colours that change from line to line, the pads, keys and the mouse.
- `[socrates]`: the menu of each model, and all eight cartridges (local).

## Sources

MAME's `src/mame/vtech/socrates.cpp` and `socrates_a.cpp` (BSD-3-Clause, Jonathan Gevaryahu, with dumping help from Kevin Horton).
