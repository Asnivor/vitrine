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

## Notes

- The voices' third register makes sounds that nobody has described. It is silent.

## Open items

In the issue tracker, under [`core: socrates`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+socrates%22).

## Checked

- `tests/roms/socrates`, a ROM of our own: the RAM's banks through both windows, the ROM's and a cartridge's, the interrupt, the beam's bits, both
  voices, colours that change from line to line, the pads, keys and the mouse.
- `[socrates]`: the menu of each model, and all eight cartridges (local).

## Sources

MAME's `src/mame/vtech/socrates.cpp` and `socrates_a.cpp` (BSD-3-Clause, Jonathan Gevaryahu, with dumping help from Kevin Horton).
