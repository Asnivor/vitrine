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
- **The speech module** is plugged in, in the model's language, when its ROMs are there; the setting "Speech module" takes it out. It has a volume of
  its own. The chip is Toshiba's TC8802 (`src/devices/sound/tc8802`).

## Open

- **Speech in French.** The Saitout's module has ROMs of its own (`speech_fra_internal.bin`, `speech_fra_vsm1.bin`). They are dumped, but we have no
  copy: the Saitout is silent until it is given them.
- **The voice's tone.** The speech chip's loudness and coefficient tables were never read out. They are estimates, fitted to a recording.
- **The processor's speed.** The picture takes the RAM from it for part of the time, and nobody has measured which cycles. It runs at nine twentieths
  of its clock, as in MAME.
- **The receiver's chip** was never read out. How soon a held key counts again is a guess.
- The voices' third register makes sounds that nobody has described. It is silent.
- The touch pad, and the Video Painter of 1991 with the same gate array, whose tablet speaks to a chip that isn't dumped.

## Checked

- `tests/roms/socrates`, a ROM of our own: the RAM's banks through both windows, the ROM's and a cartridge's, the interrupt, the beam's bits, both
  voices, colours that change from line to line, the pads, keys and the mouse.
- `[socrates]`: the menu of each model, all eight cartridges, and that the module says its greeting in English and German (local).

## Sources

MAME's `src/mame/vtech/socrates.cpp` and `socrates_a.cpp` (BSD-3-Clause, Jonathan Gevaryahu, with dumping help from Kevin Horton), and its
`src/devices/sound/tc8802.cpp` for the speech (pull request 16403, BSD-3-Clause, Jonathan Gevaryahu and Klaus Hotsummer).
